// Pase 1: entra lo que ha cambiado la CPU (posiciones de las unidades que mueve la CPU, teletransportes, altas)
layout(local_size_x = 64) in;

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= uCount) return;
    uint f = flagsOf(i);
    if ((f & F_ACTIVE) == 0u) return;

    Sim s = sims[i];
    vec2 p = inPos[i].xz;
    bool gpu   = (f & F_GPU) != 0u;
    bool reset = (f & (F_TELEPORT | F_FRESH)) != 0u;

    if (reset) {
        s.pos  = vec4(p, (f & F_FRESH) != 0u ? 0.0 : s.pos.z, 0.0);
        s.vel  = vec4(0.0, 0.0, 0.0, (f & F_FRESH) != 0u ? 0.0 : s.vel.w);
        s.misc = vec4(p, 0.0, (f & F_FRESH) != 0u ? 0.0 : s.misc.w);
        if ((f & F_FRESH) != 0u) s.extra = vec4(0.0);
    } else if (!gpu) {
        // La mueve la CPU: su velocidad se mide con lo que se ha movido desde el frame anterior (para el peso y la animacion)
        vec2 v = (uDt > 0.0) ? (p - s.pos.xy) / uDt : vec2(0.0);
        float l = length(v);
        if (l > 20.0) v *= 20.0 / l;
        s.vel.xy = v;
        s.pos.xy = p;
    }
    s.pp    = vec4(s.pos.xy, 0.0, 0.0);
    s.steer = vec4(0.0);
    sims[i] = s;
}
