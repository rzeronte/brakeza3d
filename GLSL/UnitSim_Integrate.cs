// Pase 4: integrar, colisionar con la rejilla caminable, detectar llegada y atasco, escribir eventos.
layout(local_size_x = 64) in;

uniform float uTurnRate;    // rad/s de giro del rumbo hacia la velocidad
uniform float uStuckTime;   // s entre comprobaciones de atasco
uniform float uStuckDist;   // u minimos recorridos en ese tiempo

uniform uint  uHazards;     // coches en hazards[]
uniform vec4  uHz;          // horizonte (s), huida maxima (u/s), huida minima (u/s), margen (u)

const uint EV_ARRIVED = 1u;
const uint EV_STUCK   = 2u;

bool gNoGrid = false;

vec2 slide(vec2 p, vec2 np, inout vec2 v)
{
    if (uHasGrid == 0 || gNoGrid || walkableAt(np) || !walkableAt(p)) return np;
    if (walkableAt(vec2(np.x, p.y))) { v.y = 0.0; return vec2(np.x, p.y); }
    if (walkableAt(vec2(p.x, np.y))) { v.x = 0.0; return vec2(p.x, np.y); }
    v = vec2(0.0);
    return p;
}

// Huida de los coches (como CrowdSolver): quien esta en la franja por la que pasara un coche dentro del horizonte sale de lado, por el lado
// caminable mas corto, con la rapidez justa para salir antes del impacto. Devuelve el desplazamiento de este frame.
vec2 hazardFlee(uint i, vec2 p, float radius, vec2 vel)
{
    float bestSpeed = 0.0, bestNeed = 0.0;
    vec2 bestDir = vec2(0.0);
    float T = max(uHz.x, 0.05);
    for (uint h = 0u; h < uHazards; ++h) {
        vec4 A = hazards[h].a, B = hazards[h].b;
        vec2 d = p - A.xy;
        float reach = B.x + B.y + radius + uHz.w + B.z * T + 1.0;
        if (dot(d, d) > reach * reach) continue;
        vec2 hd = A.zw;
        vec2 lat = vec2(-hd.y, hd.x);
        float u = dot(d, hd), v = dot(d, lat);
        float halfWid = B.y + radius + uHz.w;
        float av = abs(v);
        if (av >= halfWid) continue;
        float bodyFront = B.x + radius + uHz.w;
        if (u < -bodyFront || u > bodyFront + B.z * T) continue;
        float need = halfWid - av + 0.1;
        float ttc = (u > bodyFront) ? (u - bodyFront) / max(B.z, 0.1) : 0.0;
        float sp = min(uHz.y, max(uHz.z, need / max(ttc, 0.12)));
        if (sp <= bestSpeed) continue;
        float side = (v > 0.3) ? 1.0 : ((v < -0.3) ? -1.0 : 0.0);
        if (side == 0.0) {
            float vl = dot(vel, lat);
            side = (abs(vl) > 0.2) ? sign(vl) : (((i & 1u) == 1u) ? 1.0 : -1.0);
        }
        if (uHasGrid != 0 && !gNoGrid && walkableAt(p)) {
            bool ok = true;
            for (int q = 1; q <= 4; ++q) if (!walkableAt(p + lat * (0.25 * float(q) * side * need))) { ok = false; break; }
            if (!ok) {
                ok = true;
                for (int q = 1; q <= 4; ++q) if (!walkableAt(p - lat * (0.25 * float(q) * side * need))) { ok = false; break; }
                if (!ok) continue;   // ningun lado caminable
                side = -side;
            }
        }
        bestSpeed = sp; bestNeed = need; bestDir = lat * side;
    }
    if (bestSpeed <= 0.0) return vec2(0.0);
    return bestDir * min(bestSpeed * uDt, bestNeed);
}

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= uCount) return;
    if (!isActive(i)) return;

    Sim s = sims[i];
    AgentIn a = agents[i];
    vec2 p = s.pos.xy;
    vec2 push = s.steer.zw;
    gNoGrid = (flagsOf(i) & F_NOGRID) != 0u;
    if (uHazards > 0u) push += hazardFlee(i, p, a.params.x, s.vel.xy);

    if (isGpu(i)) {
        float seq = a.goal2.y;
        if (s.extra.x != seq) {   // meta nueva: contadores de atasco a cero
            s.extra.x = seq;
            s.misc.xy = p; s.misc.z = 0.0; s.pos.w = 0.0;
        }
        bool moving = seq > 0.0 && s.misc.w != seq;

        vec2 v = s.vel.xy;
        vec2 des = s.steer.xy;
        vec2 dv = des - v;
        float rate = (dot(des, des) > dot(v, v)) ? a.params.y : a.params.z;
        float m = rate * uDt;
        float l = length(dv);
        if (l > m && l > 1e-5) dv *= m / l;
        v += dv;

        vec2 np = slide(p, p + v * uDt + push, v);

        float sp = length(v);
        if (sp > 0.05) {
            float th = atan(v.x, v.y);
            float d = mod(th - s.pos.z + PI, 2.0 * PI) - PI;
            s.pos.z += d * min(1.0, uTurnRate * uDt);
        }
        s.pos.xy = np;
        s.vel.xy = v;

        if (moving) {
            float dist = length(a.goal.xy - np);
            if (dist < a.goal.z) {
                s.misc.w = seq;
                emitEvent(i, EV_ARRIVED, uint(seq), 0u);
            } else {
                s.pos.w += uDt;
                if (s.pos.w >= uStuckTime) {
                    if (length(np - s.misc.xy) < uStuckDist) {
                        s.misc.z += 1.0;
                        emitEvent(i, EV_STUCK, uint(seq), uint(s.misc.z));
                    } else {
                        s.misc.z = 0.0;
                    }
                    s.misc.xy = np;
                    s.pos.w = 0.0;
                }
            }
        }
        s.pp.zw = vec2(0.0);
    } else {
        // La mueve la CPU: solo la separacion, que la CPU aplica como desplazamiento
        vec2 v = vec2(0.0);
        vec2 np = (dot(push, push) > 0.0) ? slide(p, p + push, v) : p;
        s.pp.zw = np - p;
        s.pos.xy = np;
    }
    sims[i] = s;
}
