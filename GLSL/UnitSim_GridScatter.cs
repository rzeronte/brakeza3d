// Pase 2d: ordenar (counting sort): cada unidad a su puesto dentro de su cubo
layout(local_size_x = 64) in;

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= uCount) return;
    uvec2 c = unitCell[i];
    if (c.x == INF) return;
    sortedIdx[cellStart[c.x] + c.y] = i;
}
