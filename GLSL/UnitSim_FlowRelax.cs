// Campo de flujo: una oleada de relajacion (distancia en decimas de celda a la meta, 10 recto y 14 en diagonal) sobre la rejilla caminable.
// UnitSimGPU lanza varias por frame hasta cubrir la rejilla; mientras una celda no tenga distancia, la unidad va en linea recta.
layout(local_size_x = 256) in;

uniform uint uFieldBase;    // campo * gs * gs

void main()
{
    uint idx = gl_GlobalInvocationID.x;
    uint n = uint(uGs * uGs);
    if (idx >= n) return;
    if (walk[idx] == 0u) return;
    uint cur = fields[uFieldBase + idx];
    if (cur == 0u) return;
    ivec2 c = ivec2(int(idx) % uGs, int(idx) / uGs);
    uint best = cur;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dz == 0) continue;
            ivec2 nb = c + ivec2(dx, dz);
            if (!walkableCell(nb)) continue;
            bool diag = dx != 0 && dz != 0;
            if (diag && (!walkableCell(c + ivec2(dx, 0)) || !walkableCell(c + ivec2(0, dz)))) continue;
            uint dn = fields[uFieldBase + uint(wkIndex(nb))];
            if (dn == INF) continue;
            uint cand = dn + (diag ? 14u : 10u);
            if (cand < best) best = cand;
        }
    }
    if (best < cur) fields[uFieldBase + idx] = best;
}
