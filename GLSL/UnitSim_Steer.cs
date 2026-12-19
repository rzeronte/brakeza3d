// Pase 3: steering. Campo de flujo (o linea recta) + separacion con los vecinos + frenado al llegar.
// Escribe la velocidad deseada y el empuje de separacion; no mueve a nadie (eso es el pase 4).
layout(local_size_x = 64) in;

uniform float uSepGain;     // peso de la separacion suave en la velocidad deseada
uniform float uSepRange;    // multiplica la suma de radios: hasta donde se nota la separacion suave
uniform float uStiff;       // fraccion del solape que se corrige por frame
uniform float uMaxPush;     // u/s maximos de correccion por solape

uniform uint  uHazards;     // coches en hazards[] (a = x,z,rumbo; b = medio largo, medio ancho, velocidad)
uniform float uHzMargin;    // margen alrededor de la caja del coche

const int MAX_NEIGH = 48;
const float CAR_LOOK = 6.0;       // u por delante en las que se rodea un coche parado o lento
const float CAR_SLOW = 3.0;       // u/s: por debajo, el coche es un obstaculo que se rodea (los que van rapido los cubre la huida del pase 4)

// Coche parado o lento en mi camino (p. ej. tapando medio paso de peatones): rodearlo por el extremo mas cercano (morro o cola) en vez
// de empujar contra su costado. Devuelve un empuje lateral a lo largo del eje del coche (0 si no hay ninguno delante).
vec2 carDetour(uint i, vec2 p, vec2 mdir, float r, float goalDist)
{
    vec2 best = vec2(0.0);
    float bestT = 1e9;
    float look = min(CAR_LOOK, goalDist + r);
    for (uint h = 0u; h < uHazards; ++h) {
        vec4 A = hazards[h].a, B = hazards[h].b;
        if (B.z > CAR_SLOW) continue;
        vec2 d = p - A.xy;
        float L = B.x + r + uHzMargin, W = B.y + r + uHzMargin;
        float reach = L + W + look;
        if (dot(d, d) > reach * reach) continue;
        vec2 hd = A.zw;
        vec2 lat = vec2(-hd.y, hd.x);
        float u = dot(d, hd), v = dot(d, lat);
        float mu = dot(mdir, hd), mv = dot(mdir, lat);
        // rayo (u,v) + t*(mu,mv), t en [0, look], contra la caja [-L,L]x[-W,W] (slabs)
        float t0 = 0.0, t1 = look;
        if (abs(mu) < 1e-4) { if (abs(u) > L) continue; }
        else { float a0 = (-L - u) / mu, a1 = (L - u) / mu; t0 = max(t0, min(a0, a1)); t1 = min(t1, max(a0, a1)); }
        if (abs(mv) < 1e-4) { if (abs(v) > W) continue; }
        else { float b0 = (-W - v) / mv, b1 = (W - v) / mv; t0 = max(t0, min(b0, b1)); t1 = min(t1, max(b0, b1)); }
        if (t0 > t1 || t0 >= bestT) continue;
        // extremo: el mas cercano a mi; empatado, el que ya apunta mi marcha y si no, uno fijo por agente (no se reparten a lo loco)
        float s = (abs(u) > 0.3) ? sign(u) : ((abs(mu) > 0.2) ? sign(mu) : (((i & 1u) == 1u) ? 1.0 : -1.0));
        // aun lejos del extremo: empuje fuerte; ya casi en la esquina, se suaviza para no pasarse
        float gap = L - u * s;   // u que faltan hasta dejar atras el extremo elegido
        float k = clamp(gap / max(L, 0.5), 0.35, 1.0) * (1.0 - t0 / max(look, 0.01) * 0.5);
        best = hd * s * k;
        bestT = t0;
    }
    return best;
}
const float LOOK = 3.0;     // u por delante en las que se anticipa a quien viene de frente o esta parado en el camino

vec2 flowDir(uint fi, vec2 p, vec2 dirDefault, float hand)
{
    if (uHasGrid == 0) return dirDefault;
    uint base = fi * uint(uGs * uGs);
    ivec2 wc = wkCell(p);
    uint d0 = fields[base + uint(wkIndex(wc))];
    if (d0 == INF || d0 == 0u) return dirDefault;
    float cellW = uWk.z / float(uGs);
    if (float(d0) * 0.1 * cellW < hand) return dirDefault;   // ya cerca de la meta del campo: directo a su puesto
    ivec2 cur = wc;
    for (int st = 0; st < 3; ++st) {
        ivec2 best = cur;
        uint bd = fields[base + uint(wkIndex(cur))];
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dz == 0) continue;
                ivec2 n = cur + ivec2(dx, dz);
                if (!walkableCell(n)) continue;
                if (dx != 0 && dz != 0 && (!walkableCell(cur + ivec2(dx, 0)) || !walkableCell(cur + ivec2(0, dz)))) continue;
                uint dn = fields[base + uint(wkIndex(n))];
                if (dn < bd) { bd = dn; best = n; }
            }
        }
        if (best == cur) break;
        cur = best;
    }
    if (cur == wc) return dirDefault;
    vec2 v = wkCellCenter(cur) - p;
    float l = length(v);
    return (l > 1e-4) ? v / l : dirDefault;
}

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= uCount) return;
    if (!isActive(i)) return;

    Sim s = sims[i];
    AgentIn a = agents[i];
    vec2 p = s.pos.xy;
    float ri = a.params.x;
    float mi = massOf(i);
    bool gpu = isGpu(i);
    float seq = a.goal2.y;
    bool moving = gpu && seq > 0.0 && s.misc.w != seq;

    // Rumbo de marcha (para anticipar): hacia la meta
    vec2 mdir = vec2(0.0);
    if (moving) {
        vec2 to = a.goal.xy - p;
        float l = length(to);
        if (l > 1e-4) mdir = to / l;
    }
    vec2 perp = vec2(mdir.y, -mdir.x);   // misma regla para todos: dos que se cruzan de frente se apartan a lados opuestos (se forman carriles)
    vec2 avoid = vec2(0.0);
    bool civ = (flagsOf(i) & F_NOGRID) != 0u;   // civil (sus rutas cruzan la calzada)

    // Vecinos (3x3 celdas de la rejilla hash)
    vec2 push = vec2(0.0);
    vec2 sepV = vec2(0.0);
    ivec2 c = cellOf(p);
    int seen = 0;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) {
            uint b = bucketOf(c + ivec2(dx, dz));
            uint st = cellStart[b];
            uint n = cellCount[b];
            for (uint k = 0u; k < n && seen < MAX_NEIGH; ++k) {
                uint j = sortedIdx[st + k];
                if (j == i) continue;
                vec2 d = p - sims[j].pos.xy;
                float rr = ri + agents[j].params.x;
                if (moving) {
                    // Anticipacion: alguien por delante en mi camino (de frente, mas lento o parado) -> me aparto de lado antes de tocarle
                    float along = -dot(d, mdir);
                    if (along > 0.0 && along < LOOK) {
                        float lat = -dot(d, perp);   // >0: esta a mi lado perp
                        float clear = rr + 0.25;
                        float alat = abs(lat);
                        vec2 vj = sims[j].vel.xy;
                        float closing = dot(s.vel.xy - vj, mdir);   // a que ritmo me acerco a el
                        if (alat < clear && closing > 0.05) {
                            float side = (alat > 0.05) ? -sign(lat) : 1.0;   // centrado: todos al mismo lado (+perp)
                            avoid += perp * side * (1.0 - along / LOOK) * (clear - alat) / clear;
                        }
                    }
                }
                float range = rr * uSepRange;
                float d2 = dot(d, d);
                if (d2 >= range * range) continue;
                ++seen;
                float dist = sqrt(d2);
                vec2 nrm = (dist > 1e-4) ? d / dist : vec2(cos(float(i) * 2.399), sin(float(i) * 2.399));
                // Porosidad entre civiles en marcha que se cruzan (de frente o en angulo): se rozan y pasan en vez de hacer de muro.
                // Solo el empuje y la separacion entre ellos se ablandan; el apartarse de lado (avoid) sigue entero y forma los carriles.
                float poro = 1.0;
                if (moving && civ && (flagsOf(j) & F_NOGRID) != 0u) {
                    vec2 vj = sims[j].vel.xy;
                    float lj = length(vj);
                    if (lj > 0.3) {
                        float cosd = dot(vj / lj, mdir);
                        poro = (cosd < -0.3) ? 0.3 : ((cosd < 0.5) ? 0.6 : 1.0);
                    }
                }
                if (dist < rr) {
                    float mj = massOf(j);
                    push += nrm * (rr - dist) * uStiff * (mj / (mi + mj)) * poro;
                }
                sepV += nrm * (1.0 - dist / range) * poro;
            }
        }
    }
    float maxP = uMaxPush * uDt;
    float lp = length(push);
    if (lp > maxP && lp > 1e-6) push *= maxP / lp;

    vec2 des = vec2(0.0);
    if (moving) {
        vec2 tgt = a.goal.xy;
        vec2 to = tgt - p;
        float dist = length(to);
        vec2 dir = (dist > 1e-4) ? to / dist : vec2(0.0);
        float maxS = a.goal2.x;
        float slowR = a.goal2.z;
        float hand = a.goal2.w;
        if (a.goal.w >= 0.0 && dist > hand) dir = flowDir(uint(a.goal.w), p, dir, hand);
        if (uHazards > 0u && dist > 1e-4) {
            vec2 det = carDetour(i, p, dir, ri, dist);
            if (dot(det, det) > 1e-6) {
                // el rodeo manda sobre el rumbo: se camina a lo largo del coche y, pasado el extremo, se vuelve a la meta
                vec2 nd = dir * 0.35 + det * 1.6;
                float ln = length(nd);
                if (ln > 1e-4) dir = nd / ln;
            }
        }
        float sp = maxS;
        if (slowR > 0.0 && dist < slowR) sp = maxS * max(dist / slowR, 0.12);
        des = dir * sp;
        // separacion suave: se aparta antes de tocarse (solo en marcha; parada solo la empuja la correccion dura)
        float ls = length(sepV);
        if (ls > 1.0) sepV /= ls;
        des += sepV * uSepGain * maxS;
        float la = length(avoid);
        if (la > 1.0) avoid /= la;
        des += avoid * 0.9 * maxS;
        float ld = length(des);
        if (ld > maxS && ld > 1e-5) des *= maxS / ld;
    }
    sims[i].steer = vec4(des, push);
}
