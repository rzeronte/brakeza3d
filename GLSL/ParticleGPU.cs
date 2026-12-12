#version 430 core

// ============================================================
// Particle compute shader: nacimiento + simulación de un emisor en la GPU.
// Mismo comportamiento que ParticleEmitter::Draw/DrawGPU en CPU (ParticlesContext):
//   · formas de emisión (POINT, BOX, SPHERE, CONE, CYLINDER, TORUS, MESH) y dirección AXIS/OUTWARD
//   · espiral de salida (SPIRAL_*) y vórtice (SWIRL_*)
//   · gravedad, ruido de dirección que conserva el módulo, frenado
//   · giro de cada partícula (ROTATION_*): rotation.x = ángulo, rotation.y = velocidad de giro (rad, rad/s).
//     El balanceo (FLUTTER_*) lo calcula ParticleGPU.vs a partir de ese ángulo
//   · alpha de nacimiento en [MIN_ALPHA, MAX_ALPHA]/255 guardado en `force`; el desvanecimiento por vida lo aplica ParticleGPU.vs
//
// Los huecos de nacimiento son un anillo: el CPU dice cuántas nacen este frame (spawnCount, que acumula la fracción entre
// frames) y desde qué hueco (spawnHead); el hueco i nace si (i - spawnHead) mod N < spawnCount. Con la reserva llena
// sobrescribe las más viejas, como hace la ruta CPU.
// ============================================================

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

struct OCParticle {
    vec4 position;   // xyz = posición en el mundo, w = tamaño base
    vec4 rotation;   // x = ángulo (rad), y = velocidad de giro (rad/s)
    vec4 velocity;   // xyz = velocidad (u/s)
    float timeToLive;
    float timeLiving;
    float force;     // alpha de nacimiento, 0..1
    float enabled;   // 1.0 = viva, 0.0 = muerta
};

layout(std430, binding = 0) buffer OCParticles {
    OCParticle particles[];
};

// Triángulos de la malla de emisión (EmitterShape::MESH), en espacio local de la malla; a.w = área acumulada
struct MeshTri {
    vec4 a;
    vec4 b;
    vec4 c;
    vec4 na;   // normal en a; na.w = 1 si la malla trae normales (si no, se usa la normal geométrica)
    vec4 nb;
    vec4 nc;
};

layout(std430, binding = 1) readonly buffer ShapeMesh {
    MeshTri tris[];
};

uniform int   numParticles;
uniform int   spawnCount;
uniform int   spawnHead;
uniform uint  seed;
uniform float deltaTime;

uniform vec3  origin;
uniform vec3  axis;              // eje de emisión (unitario): el "arriba" del emisor
uniform mat3  emitterBasis;      // columnas = ejes locales del emisor en el mundo (la forma gira con él)

uniform float gravity;
uniform float particleLifespan;
uniform float smokeAngleRange;
uniform float minVelocity;
uniform float maxVelocity;
uniform float alphaMin;
uniform float alphaMax;
uniform float positionNoise;
uniform float velocityNoise;     // ya escalado: VELOCITY_NOISE * 0.5 * delta * 60
uniform float deceleration;      // ya escalado: DECELERATION_FACTOR ^ (delta * 60)
uniform float particleSizeScale;

uniform bool  rotationRandomStart;
uniform float rotationSpeedMin;  // grados/s
uniform float rotationSpeedMax;
uniform bool  rotationRandomDir;

uniform float swirlSpeed;        // grados/s
uniform float swirlPull;
uniform float spiralRadialSpeed;
uniform int   spiralArms;
uniform float spiralPhase;       // acimut de la primera partícula de este frame (rad)
uniform float spiralStep;        // avance del acimut por partícula (rad)
uniform int   spiralArmStart;    // brazo de la primera partícula de este frame

uniform bool  useShape;
uniform int   shapeType;         // 0 POINT, 1 BOX, 2 SPHERE, 3 CONE, 4 CYLINDER, 5 TORUS, 6 MESH
uniform float shapeRadius;
uniform float shapeHeight;
uniform float shapeTubeRadius;
uniform vec3  shapeSize;
uniform bool  shapeSurfaceOnly;
uniform bool  shapeOutward;      // SHAPE_DIRECTION == OUTWARD
uniform int   meshTriCount;
uniform mat4  meshModel;

const float TWO_PI = 6.2831853;

// ── Aleatorios ────────────────────────────────────────────────────────────────────────────────
uint rngState;

uint pcg(uint v)
{
    uint s = v * 747796405u + 2891336453u;
    uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}

float rnd()
{
    rngState = pcg(rngState);
    return float(rngState >> 8u) * (1.0 / 16777216.0);     // [0, 1)
}

float rr(float a, float b) { return a + (b - a) * rnd(); }

vec3 safeNormalize(vec3 v, vec3 fallback)
{
    float l = length(v);
    return l > 1e-6 ? v / l : fallback;
}

vec3 randomUnitVector()
{
    float z = rr(-1.0, 1.0);
    float a = rr(0.0, TWO_PI);
    float r = sqrt(max(0.0, 1.0 - z * z));
    return vec3(r * cos(a), z, r * sin(a));
}

// Ángulos aleatorios de ±rangeDeg por eje: se aplican Z, luego Y y luego X (igual que AddNoiseToDirection en CPU)
vec3 addNoiseToDirection(vec3 d, float rangeDeg)
{
    float nx = radians(rr(-rangeDeg, rangeDeg));
    float ny = radians(rr(-rangeDeg, rangeDeg));
    float nz = radians(rr(-rangeDeg, rangeDeg));
    float cx = cos(nx), sx = sin(nx), cy = cos(ny), sy = sin(ny), cz = cos(nz), sz = sin(nz);

    float x = d.x * cz - d.y * sz;
    float y = d.x * sz + d.y * cz;
    float z = d.z;

    float x2 = x * cy + z * sy;
    z = -x * sy + z * cy;
    x = x2;

    float y2 = y * cx - z * sx;
    z = y * sx + z * cx;
    y = y2;

    return normalize(vec3(x, y, z));
}

vec3 addNoiseKeepingSpeed(vec3 v, float rangeDeg)
{
    float speed = length(v);
    if (speed < 1e-6 || rangeDeg <= 0.0) return v;
    return addNoiseToDirection(v, rangeDeg) * speed;
}

vec3 rotateAroundAxis(vec3 v, vec3 ax, float angle)
{
    float c = cos(angle), s = sin(angle);
    return v * c + cross(ax, v) * s + ax * dot(ax, v) * (1.0 - c);
}

// ── Formas de emisión ─────────────────────────────────────────────────────────────────────────
// Punto de la forma en el espacio LOCAL del emisor (eje Y = su "arriba") y normal hacia fuera en ese punto
void sampleLocalShape(out vec3 p, out vec3 n)
{
    const vec3 up = vec3(0.0, 1.0, 0.0);
    bool surface = shapeSurfaceOnly;
    p = vec3(0.0);
    n = up;

    if (shapeType == 1) {                                   // BOX
        vec3 h = max(shapeSize, vec3(0.0)) * 0.5;
        if (surface) {
            float ax = h.y * h.z, ay = h.x * h.z, az = h.x * h.y;
            float pick = rr(0.0, max(1e-9, ax + ay + az));
            float s = rr(-1.0, 1.0), t = rr(-1.0, 1.0);
            float sg = rnd() < 0.5 ? 1.0 : -1.0;
            if (pick < ax)           { p = vec3(sg * h.x, s * h.y, t * h.z); n = vec3(sg, 0.0, 0.0); }
            else if (pick < ax + ay) { p = vec3(s * h.x, sg * h.y, t * h.z); n = vec3(0.0, sg, 0.0); }
            else                     { p = vec3(s * h.x, t * h.y, sg * h.z); n = vec3(0.0, 0.0, sg); }
        } else {
            p = vec3(rr(-h.x, h.x), rr(-h.y, h.y), rr(-h.z, h.z));
            n = safeNormalize(p, randomUnitVector());
        }
    } else if (shapeType == 2) {                            // SPHERE
        float r = max(0.0, shapeRadius);
        vec3 u = randomUnitVector();
        float d = surface ? r : r * pow(rnd(), 1.0 / 3.0);
        p = u * d;
        n = u;
    } else if (shapeType == 3) {                            // CONE: vértice en el emisor, se abre hacia +Y
        float r = max(0.0, shapeRadius), h = max(0.0001, shapeHeight);
        float phi = rr(0.0, TWO_PI);
        vec3 radial = vec3(cos(phi), 0.0, sin(phi));
        float t, rho;
        if (surface) { t = sqrt(rnd()); rho = r * t; }
        else         { t = pow(rnd(), 1.0 / 3.0); rho = r * t * sqrt(rnd()); }
        p = radial * rho + up * (h * t);
        n = safeNormalize(radial * h - up * r, up);
    } else if (shapeType == 4) {                            // CYLINDER
        float r = max(0.0, shapeRadius), h = max(0.0, shapeHeight);
        float phi = rr(0.0, TWO_PI);
        vec3 radial = vec3(cos(phi), 0.0, sin(phi));
        if (surface) {
            float side = TWO_PI * r * h, cap = 3.14159265 * r * r;
            float pick = rr(0.0, max(1e-9, side + 2.0 * cap));
            if (pick < side) {
                p = radial * r + up * rr(-h * 0.5, h * 0.5);
                n = radial;
            } else {
                float sg = (pick < side + cap) ? 1.0 : -1.0;
                p = radial * (r * sqrt(rnd())) + up * (sg * h * 0.5);
                n = up * sg;
            }
        } else {
            p = radial * (r * sqrt(rnd())) + up * rr(-h * 0.5, h * 0.5);
            n = radial;
        }
    } else if (shapeType == 5) {                            // TORUS: anillo en XZ
        float R = max(0.0, shapeRadius), r = max(0.0, shapeTubeRadius);
        float theta = rr(0.0, TWO_PI);
        vec3 ring = vec3(cos(theta), 0.0, sin(theta));
        float psi = 0.0, rho = r;
        // Rechazo: el anillo es más largo por fuera que por dentro
        for (int attempt = 0; attempt < 8; attempt++) {
            psi = rr(0.0, TWO_PI);
            rho = surface ? r : r * sqrt(rnd());
            if (rr(0.0, 1.0) <= (R + rho * cos(psi)) / max(1e-6, R + r)) break;
        }
        p = ring * (R + rho * cos(psi)) + up * (rho * sin(psi));
        n = ring * cos(psi) + up * sin(psi);
    } else {                                                // POINT (y MESH, que se muestrea aparte)
        n = randomUnitVector();
    }
}

// Punto de la superficie de la malla: triángulo elegido por área acumulada (búsqueda binaria), punto uniforme (baricéntricas)
bool sampleMeshSurface(out vec3 offset, out vec3 outward)
{
    offset = vec3(0.0);
    outward = vec3(0.0, 1.0, 0.0);
    if (meshTriCount <= 0) return false;

    float total = tris[meshTriCount - 1].a.w;
    float pick = rr(0.0, total);
    int lo = 0, hi = meshTriCount - 1;
    while (lo < hi) {                                       // primer triángulo con área acumulada >= pick
        int mid = (lo + hi) >> 1;
        if (tris[mid].a.w >= pick) hi = mid; else lo = mid + 1;
    }
    MeshTri t = tris[lo];

    float r1 = sqrt(rnd()), r2 = rnd();
    float wa = 1.0 - r1, wb = r1 * (1.0 - r2), wc = r1 * r2;

    vec3 a = (meshModel * vec4(t.a.xyz, 1.0)).xyz;
    vec3 b = (meshModel * vec4(t.b.xyz, 1.0)).xyz;
    vec3 c = (meshModel * vec4(t.c.xyz, 1.0)).xyz;
    vec3 world = a * wa + b * wb + c * wc;

    vec3 n;
    if (t.na.w > 0.5) n = mat3(meshModel) * (t.na.xyz * wa + t.nb.xyz * wb + t.nc.xyz * wc);
    else              n = cross(b - a, c - a);

    offset = world - origin;
    outward = safeNormalize(n, vec3(0.0, 1.0, 0.0));
    return true;
}

// Velocidad extra de salida hacia fuera del eje (SPIRAL_RADIAL_SPEED) en el acimut de esta partícula (k = orden de nacimiento este frame)
vec3 spiralLaunchVelocity(int k)
{
    if (spiralRadialSpeed == 0.0) return vec3(0.0);

    vec3 helper = abs(axis.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 u = normalize(cross(helper, axis));
    vec3 v = cross(axis, u);

    float azimuth = spiralPhase + spiralStep * float(k);
    if (spiralArms > 0) azimuth += TWO_PI * float((spiralArmStart + k) % spiralArms) / float(spiralArms);
    else                azimuth += rr(0.0, TWO_PI);
    return (u * cos(azimuth) + v * sin(azimuth)) * spiralRadialSpeed;
}

void spawn(inout OCParticle p, int k)
{
    p.timeToLive = particleLifespan;
    p.timeLiving = 0.0;
    p.enabled    = 1.0;

    float halfNoise = positionNoise * 0.5;
    vec3 pos = origin + vec3(rr(-halfNoise, halfNoise), rr(-halfNoise, halfNoise), rr(-halfNoise, halfNoise));

    vec3 dir = axis;
    if (useShape) {
        vec3 offset = vec3(0.0), outward = vec3(0.0, 1.0, 0.0);
        bool ok;
        if (shapeType == 6) {
            ok = sampleMeshSurface(offset, outward);
        } else {
            vec3 lp, ln;
            sampleLocalShape(lp, ln);
            offset  = emitterBasis * lp;                    // de local a mundo: la forma gira con el emisor
            outward = safeNormalize(emitterBasis * ln, vec3(0.0, 1.0, 0.0));
            ok = true;
        }
        if (ok) {
            pos += offset;
            if (shapeOutward) dir = outward;
        }
    }
    dir = addNoiseToDirection(dir, smokeAngleRange * 0.5);

    p.position = vec4(pos, (rnd() * 0.5 + 0.1) * particleSizeScale);                  // mismo tamaño que en CPU
    p.velocity = vec4(dir * rr(minVelocity, maxVelocity) + spiralLaunchVelocity(k), 0.0);

    float angle = rotationRandomStart ? rr(0.0, TWO_PI) : 0.0;
    float spin  = radians(rr(rotationSpeedMin, rotationSpeedMax));
    if (rotationRandomDir && rnd() < 0.5) spin = -spin;
    p.rotation = vec4(angle, spin, 0.0, 0.0);

    p.force = rr(alphaMin, alphaMax) / 255.0;
}

void main()
{
    uint gid = gl_GlobalInvocationID.x;
    if (gid >= uint(numParticles)) return;
    int i = int(gid);

    rngState = pcg(seed ^ (gid * 9781u + 1u));

    OCParticle p = particles[i];

    int k = (i - spawnHead + numParticles) % numParticles;
    if (k < spawnCount) spawn(p, k);

    if (p.enabled > 0.5) {
        p.timeLiving += deltaTime;
        if (p.timeLiving >= p.timeToLive) {
            p.enabled = 0.0;
        } else {
            vec3 pos = p.position.xyz;
            vec3 vel = p.velocity.xyz;
            vel.y += gravity * deltaTime;

            if (swirlSpeed != 0.0 || swirlPull != 0.0) {
                if (swirlSpeed != 0.0) {
                    float ang = radians(swirlSpeed) * deltaTime;
                    pos = origin + rotateAroundAxis(pos - origin, axis, ang);
                    vel = rotateAroundAxis(vel, axis, ang);
                }
                if (swirlPull != 0.0) {
                    vec3 rel    = pos - origin;
                    vec3 radial = rel - axis * dot(rel, axis);
                    vel -= radial * (swirlPull * deltaTime);
                }
            }

            vel = addNoiseKeepingSpeed(vel, velocityNoise) * deceleration;
            pos += vel * deltaTime;

            p.position.xyz = pos;
            p.velocity.xyz = vel;
            p.rotation.x  += p.rotation.y * deltaTime;
        }
    }

    particles[i] = p;
}
