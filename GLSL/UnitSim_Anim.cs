// Pase 5: animacion. Clip por velocidad (reposo, andar, correr) y avance de su tiempo.
layout(local_size_x = 64) in;

uniform float uIdleMax;     // u/s por debajo: reposo
uniform float uRunMin;      // u/s desde: correr
uniform float uWalkRef;     // u/s a los que el clip de andar va a velocidad 1
uniform float uRunRef;      // u/s a los que el clip de correr va a velocidad 1

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= uCount) return;
    if (!isActive(i)) return;
    vec4 v = sims[i].vel;
    float sp = length(v.xy);
    float clip = (sp < uIdleMax) ? 0.0 : ((sp < uRunMin) ? 1.0 : 2.0);
    if (clip != v.z) { v.z = clip; v.w = 0.0; }
    float rate = (clip == 0.0) ? 1.0 : (sp / ((clip == 1.0) ? uWalkRef : uRunRef));
    v.w += uDt * rate;
    sims[i].vel = v;
}
