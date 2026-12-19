// Pase 2c: prefijo exclusivo de los contadores (un solo grupo de 1024 hilos, BUCKETS / 1024 cubos por hilo)
layout(local_size_x = 1024) in;

shared uint sh[1024];

void main()
{
    uint t = gl_LocalInvocationID.x;
    const uint PER = BUCKETS / 1024u;
    uint base = t * PER;
    uint sum = 0u;
    for (uint k = 0u; k < PER; ++k) sum += cellCount[base + k];
    sh[t] = sum;
    barrier();
    for (uint off = 1u; off < 1024u; off <<= 1u) {
        uint v = (t >= off) ? sh[t - off] : 0u;
        barrier();
        sh[t] += v;
        barrier();
    }
    uint run = sh[t] - sum;
    for (uint k = 0u; k < PER; ++k) {
        cellStart[base + k] = run;
        run += cellCount[base + k];
    }
}
