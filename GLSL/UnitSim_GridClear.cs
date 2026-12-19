// Pase 2a: rejilla de vecinos, poner a cero los contadores por cubo
layout(local_size_x = 256) in;

void main()
{
    uint b = gl_GlobalInvocationID.x;
    if (b < BUCKETS) cellCount[b] = 0u;
}
