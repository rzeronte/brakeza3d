// Pase 2b: contar unidades por cubo (cada una se queda con su puesto dentro del cubo)
layout(local_size_x = 64) in;

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= uCount) return;
    if (!isActive(i)) { unitCell[i] = uvec2(INF, 0u); return; }
    uint b = bucketOf(cellOf(sims[i].pos.xy));
    uint l = atomicAdd(cellCount[b], 1u);
    unitCell[i] = uvec2(b, l);
}
