/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Misc/CrowdSolver.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include "../../include/3D/Object3D.h"
#include "../../include/3D/Vector3D.h"
#include "../../include/Render/CrowdLOD.h"

namespace {
constexpr float PI_F = 3.14159265358979f;
constexpr float MASS_BY_PRIORITY[CrowdSolver::CROWD_MAX_PRIORITY + 1] = { 1.0f, 4.0f, 16.0f, 64.0f, 256.0f, 1024.0f };
}

CrowdSolver::CrowdSolver()
{
    bucketStart.assign(BUCKETS + 1, 0);
    cursor.assign(BUCKETS, 0);
}

uint32_t CrowdSolver::bucketOf(int cx, int cz)
{
    return ((uint32_t) cx * 73856093u ^ (uint32_t) cz * 19349663u) & (BUCKETS - 1);
}

void CrowdSolver::add(Object3D *obj, float radius, int priority, uint32_t layer, uint32_t collidesWith)
{
    if (obj == nullptr) return;
    if (obj->unitSimSlot >= 0) return;   // agente de UnitSimGPU: la separacion la hace la GPU
    priority = std::clamp(priority, -1, CROWD_MAX_PRIORITY);
    if (obj->crowdSlot >= 0 && obj->crowdSlot < (int) agents.size() && agents[obj->crowdSlot].obj == obj) {
        Agent &a = agents[obj->crowdSlot];
        a.radius = radius; a.priority = priority; a.layer = layer; a.collidesWith = collidesWith; a.hazard = false;
        return;
    }
    obj->crowdSlot = (int) agents.size();
    agents.push_back({ obj, radius, priority, layer, collidesWith, 0.0f, 0.0f, 0.0f, false });
}

void CrowdSolver::addHazard(Object3D *obj, float halfLen, float halfWid, uint32_t collidesWith, float headX, float headZ)
{
    if (obj == nullptr) return;
    add(obj, std::max(halfLen, halfWid), CROWD_MAX_PRIORITY, 0u, collidesWith);   // capa 0: nadie lo trata como agente circular
    if (!has(obj)) return;
    Agent &a = agents[obj->crowdSlot];
    a.hazard = true; a.halfL = halfLen; a.halfW = halfWid;
    const float l = std::sqrt(headX * headX + headZ * headZ);
    if (l > 1e-4f) { a.headX = headX / l; a.headZ = headZ / l; }
}

bool CrowdSolver::getConflict(const Object3D *obj, float &ttc, float &dist, bool &yield, float &otherSpeed) const
{
    if (!has(obj)) return false;
    const Agent &a = agents[obj->crowdSlot];
    if (!a.hazard || a.confTtc < 0.0f) return false;
    ttc = a.confTtc; dist = a.confDist; yield = a.confYield; otherSpeed = a.confOtherSpeed;
    return true;
}

void CrowdSolver::setHazardIntent(Object3D *obj, float speed)
{
    if (!has(obj)) return;
    Agent &a = agents[obj->crowdSlot];
    if (a.hazard) a.intent = std::max(0.0f, speed);
}

void CrowdSolver::remove(Object3D *obj)
{
    if (obj == nullptr) return;
    const int slot = obj->crowdSlot;
    if (slot < 0 || slot >= (int) agents.size() || agents[slot].obj != obj) { obj->crowdSlot = -1; return; }
    agents[slot] = agents.back();
    agents[slot].obj->crowdSlot = slot;
    agents.pop_back();
    obj->crowdSlot = -1;
}

void CrowdSolver::clear()
{
    for (auto &a : agents) a.obj->crowdSlot = -1;
    agents.clear();
}

void CrowdSolver::setPriority(Object3D *obj, int priority)
{
    if (obj == nullptr || obj->crowdSlot < 0 || obj->crowdSlot >= (int) agents.size()) return;
    agents[obj->crowdSlot].priority = std::clamp(priority, -1, CROWD_MAX_PRIORITY);
}

void CrowdSolver::setRadius(Object3D *obj, float radius)
{
    if (obj == nullptr || obj->crowdSlot < 0 || obj->crowdSlot >= (int) agents.size()) return;
    agents[obj->crowdSlot].radius = radius;
}

bool CrowdSolver::has(const Object3D *obj) const
{
    return obj != nullptr && obj->crowdSlot >= 0 && obj->crowdSlot < (int) agents.size() && agents[obj->crowdSlot].obj == obj;
}

bool CrowdSolver::getAvoidance(const Object3D *obj, float &x, float &z) const
{
    x = z = 0.0f;
    if (!cfg.enabled || !cfg.avoidEnabled || !has(obj)) return false;
    const Agent &a = agents[obj->crowdSlot];
    x = a.avoidX; z = a.avoidZ;
    return true;
}

void CrowdSolver::setGroup(Object3D *obj, uint32_t group)
{
    if (!has(obj)) return;
    Agent &a = agents[obj->crowdSlot];
    a.group = group;
    if (group == 0) a.alignX = a.alignZ = 0.0f;
}

bool CrowdSolver::getAlignment(const Object3D *obj, float &x, float &z) const
{
    x = z = 0.0f;
    if (!cfg.enabled || !has(obj)) return false;
    const Agent &a = agents[obj->crowdSlot];
    x = a.alignX; z = a.alignZ;
    return true;
}

static constexpr float kMaxBrakePerSec = 14.0f;   // u/s2: como unitDecel de las unidades

int CrowdSolver::exportHazards(std::vector<float> &out, int maxCount) const
{
    out.clear();
    if (!cfg.hazardEnabled) return 0;
    const int n = std::min((int) hazards.size(), maxCount);
    out.reserve((size_t) n * 8);
    for (int i = 0; i < n; ++i) {
        const HazardWork &h = hazards[i];
        out.insert(out.end(), { h.x, h.z, h.hx, h.hz, h.halfL, h.halfW, h.speed, 0.0f });
    }
    return n;
}

void CrowdSolver::step(float dt)
{
    const auto t0 = std::chrono::steady_clock::now();
    stats = Stats{};
    hazards.clear();
    if (!cfg.enabled || agents.empty() || dt <= 0.0f) return;

    // ── Agentes activos ────────────────────────────────────────────────────────────────────────
    work.clear();
    hazards.clear();
    float maxRadius = 0.1f;
    for (Agent &a : agents) {
        if (a.obj->isRemoved() || !a.obj->isEnabled()) { a.hasLast = false; a.alignX = a.alignZ = 0.0f; continue; }
        const Vertex3D &p = a.obj->getPosition();
        if (a.hazard) {
            // Amenaza: velocidad medida (donde el script la dejó frente a donde estaba), rumbo = su velocidad si se mueve de verdad
            const float hvx = a.hasLast ? (p.x - a.lastX) / dt : 0.0f;
            const float hvz = a.hasLast ? (p.z - a.lastZ) / dt : 0.0f;
            const float hsp = std::sqrt(hvx * hvx + hvz * hvz);
            a.confTtc = -1.0f; a.confYield = false;
            if (hsp >= cfg.hazardMinSpeed) {
                // giro del rumbo (rad/s) con constante de tiempo ~0,25 s
                const float nhx = hvx / hsp, nhz = hvz / hsp;
                const float dang = std::atan2(a.headX * nhz - a.headZ * nhx, a.headX * nhx + a.headZ * nhz);
                const float k = 1.0f - std::exp(-dt / 0.25f);
                a.omega += (std::clamp(dang / dt, -3.0f, 3.0f) - a.omega) * k;
                a.headX = nhx; a.headZ = nhz;
            } else a.omega *= 0.9f;
            a.lastX = p.x; a.lastZ = p.z; a.hasLast = true;
            if (cfg.hazardEnabled) hazards.push_back({ p.x, p.z, hvx, hvz, std::max(hsp >= cfg.hazardMinSpeed ? hsp : 0.0f, a.intent), a.headX, a.headZ, a.halfL, a.halfW, a.collidesWith, a.obj->crowdSlot, a.omega });
            continue;
        }
        int prio = a.priority;
        // Velocidad que el script ha dado al agente este frame (donde lo dejó el solver -> donde está ahora)
        const float svx = a.hasLast ? (p.x - a.lastX) / dt : 0.0f;
        const float svz = a.hasLast ? (p.z - a.lastZ) / dt : 0.0f;
        if (prio < 0) {
            // Prioridad automática: lo que el script ha movido al agente desde donde lo dejó el solver
            float motion = 0.0f;
            if (a.hasLast) motion = std::sqrt(svx * svx + svz * svz);
            a.stillT = (a.hasLast && motion < cfg.autoStillSpeed) ? a.stillT + dt : 0.0f;
            prio = a.stillT >= cfg.autoStillDelay ? cfg.autoStillPriority : cfg.autoMovingPriority;
            prio = std::clamp(prio, 0, CROWD_MAX_PRIORITY);
        }
        work.push_back({ a.obj, p.x, p.z, p.x, p.z, a.radius, MASS_BY_PRIORITY[prio], a.layer, a.collidesWith, svx, svz });
        work.back().group = a.group;
        maxRadius = std::max(maxRadius, a.radius);
    }
    const int n = (int) work.size();
    stats.agents = n;
    stats.hazards = (int) hazards.size();
    if (n < 2 && hazards.empty()) {
        for (Work &w : work) { w.obj->crowdInterior = false; w.obj->crowdNeighbors = 0; w.obj->crowdSectors = 0; }
        for (Work &w : work) { Agent &ag = agents[w.obj->crowdSlot]; ag.avoidX = ag.avoidZ = 0.0f; ag.alignX = ag.alignZ = 0.0f; ag.lastX = w.ox; ag.lastZ = w.oz; ag.hasLast = true; }
        return;
    }

    // ── Conflictos entre amenazas: primer solape de cajas dentro del horizonte (arco con giro medido). Solo se publica; no se mueve nada. ──
    if (cfg.hazardEnabled && cfg.hazardConflictEnabled && hazards.size() >= 2) {
        struct Pose { float x, z, hx, hz; };
        const int H = (int) hazards.size();
        const float step = 0.1f;
        const int steps = std::max(1, (int) std::ceil(cfg.hazardConflictHorizon / step));
        auto poseAt = [&](const HazardWork &h, float spd, float t) {
            Pose p{ h.x, h.z, h.hx, h.hz };
            const float w = h.omega;
            if (std::fabs(w) < 0.02f) { p.x += h.hx * spd * t; p.z += h.hz * spd * t; return p; }
            const float c = std::cos(w * t), s = std::sin(w * t);
            p.hx = h.hx * c - h.hz * s; p.hz = h.hx * s + h.hz * c;
            // integral del rumbo girando a velocidad angular w
            const float ix = (h.hx * s - h.hz * (1.0f - c)) / w, iz = (h.hz * s + h.hx * (1.0f - c)) / w;
            p.x += spd * ix; p.z += spd * iz;
            return p;
        };
        auto obb = [&](const Pose &a, const HazardWork &ha, const Pose &b, const HazardWork &hb) {
            const float m = cfg.hazardConflictMargin;
            const float ax[4] = { a.hx, -a.hz, b.hx, -b.hz }, az[4] = { a.hz, a.hx, b.hz, b.hx };
            const float dx = b.x - a.x, dz = b.z - a.z;
            for (int i = 0; i < 4; ++i) {
                const float ua = std::fabs(a.hx * ax[i] + a.hz * az[i]), va = std::fabs(-a.hz * ax[i] + a.hx * az[i]);
                const float ub = std::fabs(b.hx * ax[i] + b.hz * az[i]), vb = std::fabs(-b.hz * ax[i] + b.hx * az[i]);
                const float ra = ha.halfL * ua + ha.halfW * va, rb = hb.halfL * ub + hb.halfW * vb;
                if (std::fabs(dx * ax[i] + dz * az[i]) > ra + rb + m) return false;
            }
            return true;
        };
        for (int i = 0; i < H; ++i) {
            const HazardWork &A = hazards[i];
            // Rapidez de predicción: la medida (o la intención de avanzar); un coche parado sin intención NO se predice avanzando (conflictos falsos)
            const float sa = A.speed > 0.1f ? std::max(A.speed, cfg.hazardConflictMinSpeed) : 0.0f;
            for (int j = i + 1; j < H; ++j) {
                const HazardWork &B = hazards[j];
                const float sb = B.speed > 0.1f ? std::max(B.speed, cfg.hazardConflictMinSpeed) : 0.0f;
                if (A.speed < 0.5f && B.speed < 0.5f) continue;                       // dos parados: nada que frenar
                const float reach = (sa + sb) * cfg.hazardConflictHorizon + A.halfL + B.halfL + 2.0f;
                const float ddx = B.x - A.x, ddz = B.z - A.z;
                if (ddx * ddx + ddz * ddz > reach * reach) continue;
                const float dotH = A.hx * B.hx + A.hz * B.hz;
                const float lat = std::fabs(-A.hz * ddx + A.hx * ddz);
                if (dotH > 0.96f && lat < 1.5f) continue;                             // uno detrás de otro en el mismo carril: lo lleva el IDM
                for (int k = 0; k <= steps; ++k) {
                    const float t = k * step;
                    if (!obb(poseAt(A, sa, t), A, poseAt(B, sb, t), B)) continue;
                    // B sobre el flanco de A (centro de B dentro del largo de A) -> cede B; y al revés
                    const Pose pa = poseAt(A, sa, t), pb = poseAt(B, sb, t);
                    const float bAlongA = std::fabs((pb.x - pa.x) * pa.hx + (pb.z - pa.z) * pa.hz);
                    const float aAlongB = std::fabs((pa.x - pb.x) * pb.hx + (pa.z - pb.z) * pb.hz);
                    const bool bOnAflank = bAlongA < A.halfL, aOnBflank = aAlongB < B.halfL;
                    bool aYields;
                    if (bOnAflank != aOnBflank) aYields = aOnBflank;                   // el que golpea el costado cede
                    else if (std::fabs(A.speed - B.speed) > 0.5f) aYields = A.speed < B.speed;   // empate: el más lento cede
                    else aYields = A.slot > B.slot;
                    Agent &ga = agents[A.slot], &gb = agents[B.slot];
                    if (ga.confTtc < 0.0f || t < ga.confTtc) { ga.confTtc = t; ga.confDist = sa * t; ga.confYield = aYields; ga.confOtherSpeed = B.speed; }
                    if (gb.confTtc < 0.0f || t < gb.confTtc) { gb.confTtc = t; gb.confDist = sb * t; gb.confYield = !aYields; gb.confOtherSpeed = A.speed; }
                    ++stats.conflicts;
                    break;
                }
            }
        }
    }

    // ── Hash espacial (ordenación por conteo). Celda = diámetro del mayor agente: un solape solo puede ocurrir con las 8
    //    celdas vecinas. Se reconstruye en cada pasada porque los agentes se mueven al corregirse. ─────────────
    const float cell = std::max(2.0f * maxRadius + cfg.margin, 0.5f);
    const float inv = 1.0f / cell;
    cellBucket.resize(n);
    order.resize(n);

    auto build = [&](float invCell) {
        std::fill(bucketStart.begin(), bucketStart.end(), 0);
        for (int i = 0; i < n; ++i) {
            const uint32_t b = bucketOf((int) std::floor(work[i].x * invCell), (int) std::floor(work[i].z * invCell));
            cellBucket[i] = b;
            ++bucketStart[b + 1];
        }
        for (uint32_t b = 0; b < BUCKETS; ++b) bucketStart[b + 1] += bucketStart[b];
        std::copy(bucketStart.begin(), bucketStart.begin() + BUCKETS, cursor.begin());
        for (int i = 0; i < n; ++i) order[cursor[cellBucket[i]]++] = (uint32_t) i;
    };

    // ── Evasión predictiva: tiempo de colisión con la velocidad relativa de cada vecino ────────────────────
    //    Solo publica un vector por agente (Crowd.getAvoidance); la corrección dura de abajo no depende de esto.
    if (cfg.avoidEnabled && cfg.avoidHorizon > 0.0f && cfg.avoidStrength > 0.0f) {
        const float cellA = std::max(cfg.avoidRange, 0.5f);
        const float invA = 1.0f / cellA;
        const float minSp2 = cfg.avoidMinSpeed * cfg.avoidMinSpeed;
        const float alpha = cfg.avoidSmooth > 1e-4f ? 1.0f - std::exp(-dt / cfg.avoidSmooth) : 1.0f;
        build(invA);
        for (int i = 0; i < n; ++i) {
            const Work &wi = work[i];
            float tx = 0.0f, tz = 0.0f;
            if (wi.vx * wi.vx + wi.vz * wi.vz >= minSp2) {      // el agente parado no esquiva (los demás lo esquivan a él)
                float ax = 0.0f, az = 0.0f;
                const int cx = (int) std::floor(wi.x * invA), cz = (int) std::floor(wi.z * invA);
                uint32_t seen[9];
                int nSeen = 0;
                for (int dz = -1; dz <= 1; ++dz) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const uint32_t b = bucketOf(cx + dx, cz + dz);
                        bool dup = false;
                        for (int s = 0; s < nSeen; ++s) if (seen[s] == b) { dup = true; break; }
                        if (dup) continue;
                        seen[nSeen++] = b;
                        for (uint32_t k = bucketStart[b]; k < bucketStart[b + 1]; ++k) {
                            const int j = (int) order[k];
                            if (j == i) continue;
                            const Work &wj = work[j];
                            if (!((wi.collidesWith & wj.layer) && (wj.collidesWith & wi.layer))) continue;
                            const float px = wj.x - wi.x, pz = wj.z - wi.z;
                            const float d2 = px * px + pz * pz;
                            if (d2 > cellA * cellA || d2 < 1e-6f) continue;
                            const float R = wi.radius + wj.radius + cfg.margin + cfg.avoidMargin;
                            const float rvx = wi.vx - wj.vx, rvz = wi.vz - wj.vz;
                            float nx, nz, w;
                            if (d2 <= R * R) {
                                // Ya en contacto: separar suave desde ya (la corrección dura se ocupa del resto)
                                const float d = std::sqrt(d2);
                                nx = -px / d; nz = -pz / d; w = 1.0f;
                            } else {
                                const float a = rvx * rvx + rvz * rvz;
                                if (a < 1e-4f) continue;
                                const float bq = px * rvx + pz * rvz;          // > 0: se acercan
                                if (bq <= 0.0f) continue;
                                const float disc = bq * bq - a * (d2 - R * R);
                                if (disc <= 0.0f) continue;                    // pasan de largo
                                const float t = (bq - std::sqrt(disc)) / a;
                                if (t >= cfg.avoidHorizon) continue;
                                // Posición relativa en el instante del choque -> lado hacia el que apartarse
                                const float qx = -px + rvx * t, qz = -pz + rvz * t;
                                const float ql = std::sqrt(qx * qx + qz * qz);
                                if (ql > 1e-3f) { nx = qx / ql; nz = qz / ql; }
                                else { const float rl = std::sqrt(a); nx = -rvz / rl; nz = rvx / rl; }   // de frente: mismo lado para todos
                                w = 1.0f - t / cfg.avoidHorizon;
                            }
                            const float share = wj.mass / (wi.mass + wj.mass);   // el de menos masa es el que cede
                            ax += nx * w * share; az += nz * w * share;
                        }
                    }
                }
                const float am = std::sqrt(ax * ax + az * az);
                if (am > 1e-4f) {
                    const float k = cfg.avoidStrength * std::min(1.0f, am) / am;
                    tx = ax * k; tz = az * k;
                }
            }
            Agent &ag = agents[wi.obj->crowdSlot];
            ag.avoidX += (tx - ag.avoidX) * alpha;
            ag.avoidZ += (tz - ag.avoidZ) * alpha;
            if (ag.avoidX * ag.avoidX + ag.avoidZ * ag.avoidZ > 1e-4f) ++stats.avoiding;
        }
    } else {
        for (Work &w : work) { Agent &ag = agents[w.obj->crowdSlot]; ag.avoidX = ag.avoidZ = 0.0f; }
    }

    // ── Alineación: media de la velocidad de los vecinos del mismo grupo que se mueven (sin uno mismo), por alignWeight ──────
    if (cfg.alignWeight > 0.0f && cfg.alignRange > 0.0f) {
        const float cellL = std::max(cfg.alignRange, 0.5f);
        const float invL = 1.0f / cellL;
        const float r2 = cfg.alignRange * cfg.alignRange;
        build(invL);
        for (int i = 0; i < n; ++i) {
            const Work &wi = work[i];
            Agent &ag = agents[wi.obj->crowdSlot];
            ag.alignX = ag.alignZ = 0.0f;
            if (wi.group == 0) continue;
            float sx = 0.0f, sz = 0.0f;
            int cnt = 0;
            const int cx = (int) std::floor(wi.x * invL), cz = (int) std::floor(wi.z * invL);
            uint32_t seen[9];
            int nSeen = 0;
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const uint32_t b = bucketOf(cx + dx, cz + dz);
                    bool dup = false;
                    for (int s = 0; s < nSeen; ++s) if (seen[s] == b) { dup = true; break; }
                    if (dup) continue;
                    seen[nSeen++] = b;
                    for (uint32_t k = bucketStart[b]; k < bucketStart[b + 1]; ++k) {
                        const int j = (int) order[k];
                        if (j == i) continue;
                        const Work &wj = work[j];
                        if (wj.group != wi.group) continue;
                        if (wj.vx * wj.vx + wj.vz * wj.vz <= 0.01f) continue;
                        const float px = wj.x - wi.x, pz = wj.z - wi.z;
                        if (px * px + pz * pz > r2) continue;
                        sx += wj.vx; sz += wj.vz; ++cnt;
                    }
                }
            }
            if (cnt > 0) { ag.alignX = sx / (float) cnt * cfg.alignWeight; ag.alignZ = sz / (float) cnt * cfg.alignWeight; }
        }
    } else {
        for (Work &w : work) { Agent &ag = agents[w.obj->crowdSlot]; ag.alignX = ag.alignZ = 0.0f; }
    }

    // ── LOD por densidad (ver CrowdLOD.h): vecinas a menos de `range` (todas las capas: es lo que se VE apiñado) y en cuántos
    //    de los 8 sectores de 45 grados alrededor hay alguna. Interior = muchas vecinas y rodeado. Solo marca el objeto; el render decide.
    if (CrowdLOD::settings.enabled) {
        const CrowdLODSettings &dc = CrowdLOD::settings;
        const float cellD = dc.range;
        const float invD = 1.0f / cellD;
        const float r2 = cellD * cellD;
        build(invD);
        for (int i = 0; i < n; ++i) {
            const Work &wi = work[i];
            const int cx = (int) std::floor(wi.x * invD), cz = (int) std::floor(wi.z * invD);
            int count = 0;
            uint8_t sectors = 0;
            uint32_t seen[9];
            int nSeen = 0;
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const uint32_t b = bucketOf(cx + dx, cz + dz);
                    bool dup = false;
                    for (int s = 0; s < nSeen; ++s) if (seen[s] == b) { dup = true; break; }
                    if (dup) continue;
                    seen[nSeen++] = b;
                    for (uint32_t k = bucketStart[b]; k < bucketStart[b + 1]; ++k) {
                        const int j = (int) order[k];
                        if (j == i) continue;
                        const float px = work[j].x - wi.x, pz = work[j].z - wi.z;
                        const float d2 = px * px + pz * pz;
                        if (d2 > r2 || d2 < 1e-6f) continue;
                        ++count;
                        // Octante sin trigonometría: cuadrante por signos y mitad por |x| frente a |z|
                        const int q = (px >= 0.0f ? 0 : 1) | (pz >= 0.0f ? 0 : 2);
                        const int half = std::fabs(px) >= std::fabs(pz) ? 0 : 1;
                        sectors |= (uint8_t) (1u << (q * 2 + half));
                    }
                }
            }
            int nSec = 0;
            for (int s = 0; s < 8; ++s) nSec += (sectors >> s) & 1;
            Object3D *o = wi.obj;
            o->crowdNeighbors = count;
            o->crowdSectors = sectors;
            if (!o->crowdInterior) o->crowdInterior = count >= dc.enterNeighbors && nSec >= dc.interiorSectors;
            else o->crowdInterior = count >= dc.exitNeighbors && nSec >= dc.interiorSectors - 2;
            ++CrowdLOD::statsCur.agents;
            if (o->crowdInterior) ++CrowdLOD::statsCur.interior;
        }
    }

    // ── Huida de amenazas (coches): el solver aparta por su cuenta lateralmente a quien va a ser alcanzado ──────────────
    //    Franja de peligro de la amenaza (en su marco: u = a lo largo de su rumbo, v = lateral): desde su parte trasera hasta su parte
    //    delantera + rapidez * horizonte, y de ancho semiancho + radio del agente + margen. Quien está dentro sale por el lado más corto
    //    que sea caminable, con la rapidez justa para salir antes de que llegue (necesidad / tiempo hasta el impacto), tope hazardFleeSpeed.
    if (cfg.hazardEnabled && !hazards.empty() && cfg.hazardFleeSpeed > 0.0f) {
        const float T = std::max(cfg.hazardHorizon, 0.05f);
        for (int wi = 0; wi < n; ++wi) {
            Work &w = work[wi];
            float bestSpeed = 0.0f, bestLx = 0.0f, bestLz = 0.0f, bestNeed = 0.0f, bestSide = 0.0f;
            for (const HazardWork &h : hazards) {
                if (!(h.collidesWith & w.layer)) continue;
                const float dx = w.x - h.x, dz = w.z - h.z;
                const float reach = h.halfL + h.halfW + w.radius + cfg.hazardMargin + h.speed * T + 1.0f;
                if (dx * dx + dz * dz > reach * reach) continue;
                const float lx = -h.hz, lz = h.hx;                       // eje lateral (izquierda del rumbo)
                const float u = dx * h.hx + dz * h.hz;
                const float v = dx * lx + dz * lz;
                const float m = w.radius + cfg.hazardMargin;
                const float halfWid = h.halfW + m;
                const float av = std::fabs(v);
                if (av >= halfWid) continue;                             // fuera de la franja
                const float bodyFront = h.halfL + m;
                if (u < -bodyFront) continue;                            // detrás: la amenaza se aleja de él
                if (u > bodyFront + h.speed * T) continue;               // demasiado delante: aún falta
                const float need = halfWid - av + 0.1f;                  // desplazamiento lateral para quedar fuera
                const float ttc = (u > bodyFront) ? (u - bodyFront) / std::max(h.speed, 0.1f) : 0.0f;   // 0 = ya dentro
                const float speedNeeded = std::min(cfg.hazardFleeSpeed, std::max(cfg.hazardFleeFloor, need / std::max(ttc, 0.12f)));
                if (speedNeeded <= bestSpeed) continue;
                // Lado: el del propio agente; si está centrado, el de su movimiento y, si no, alterno por índice
                float side = (v > 0.3f) ? 1.0f : (v < -0.3f) ? -1.0f : 0.0f;
                if (side == 0.0f) {
                    const float vl = w.vx * lx + w.vz * lz;
                    side = (std::fabs(vl) > 0.2f) ? (vl > 0.0f ? 1.0f : -1.0f) : ((wi & 1) ? 1.0f : -1.0f);
                }
                if (walkable) {
                    const bool here = walkable(w.x, w.z);
                    // todo el segmento hasta quedar fuera de la franja, no solo el punto final (acera estrecha / pared por medio)
                    auto ok = [&](float s) {
                        if (!here) return true;
                        for (int q = 1; q <= 4; ++q) { const float f = 0.25f * q * s * need; if (!walkable(w.x + lx * f, w.z + lz * f)) return false; }
                        return true;
                    };
                    if (!ok(side)) { if (ok(-side)) side = -side; else continue; }   // ningún lado caminable: no se puede huir
                }
                bestSpeed = speedNeeded; bestLx = lx; bestLz = lz; bestNeed = need; bestSide = side;
            }
            if (bestSpeed > 0.0f) {
                const float step = std::min(bestSpeed * dt, bestNeed);
                w.x += bestLx * bestSide * step; w.z += bestLz * bestSide * step;
                w.flee += step;
                ++stats.fleeing;
            }
        }
    }

    const int iterations = std::max(1, cfg.iterations);
    for (int it = 0; it < iterations; ++it) {
        build(inv);
        int corrected = 0;
        for (int i = 0; i < n; ++i) {
            Work &wi = work[i];
            const int cx = (int) std::floor(wi.x * inv), cz = (int) std::floor(wi.z * inv);
            // cubos distintos de las 9 celdas (dos celdas pueden compartir cubo: no visitar un par dos veces)
            uint32_t seen[9];
            int nSeen = 0;
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const uint32_t b = bucketOf(cx + dx, cz + dz);
                    bool dup = false;
                    for (int s = 0; s < nSeen; ++s) if (seen[s] == b) { dup = true; break; }
                    if (dup) continue;
                    seen[nSeen++] = b;
                    for (uint32_t k = bucketStart[b]; k < bucketStart[b + 1]; ++k) {
                        const int j = (int) order[k];
                        if (j <= i) continue;       // cada par una vez
                        Work &wj = work[j];
                        if (!((wi.collidesWith & wj.layer) && (wj.collidesWith & wi.layer))) continue;
                        const float ddx = wi.x - wj.x, ddz = wi.z - wj.z;
                        const float minD = wi.radius + wj.radius + cfg.margin;
                        const float d2 = ddx * ddx + ddz * ddz;
                        if (d2 >= minD * minD) continue;
                        float nx, nz, d = std::sqrt(d2);
                        if (d < 1e-4f) {            // encima: dirección estable por pareja
                            const float ang = (float) (i * 7 + j * 13) * 2.399f;
                            nx = std::cos(ang); nz = std::sin(ang); d = 0.0f;
                        } else {
                            nx = ddx / d; nz = ddz / d;
                        }
                        const float overlap = (minD - d) * cfg.stiffness;
                        const float shareI = wj.mass / (wi.mass + wj.mass);
                        const float shareJ = wi.mass / (wi.mass + wj.mass);
                        wi.x += nx * overlap * shareI; wi.z += nz * overlap * shareI;
                        wj.x -= nx * overlap * shareJ; wj.z -= nz * overlap * shareJ;
                        ++corrected;
                    }
                }
            }
        }
        stats.pairs += corrected;
        if (corrected == 0) break;                  // ya no queda ningún solape
    }

    // ── Escritura: límite de corrección, comprobación de terreno y posición final ────────────────────
    const float capBase = cfg.maxPushSpeed > 0.0f ? cfg.maxPushSpeed * dt : 1e9f;
    for (Work &w : work) {
        const float cap = capBase + w.flee;      // la huida de una amenaza tiene su propio tope (hazardFleeSpeed)
        Agent &ag = agents[w.obj->crowdSlot];
        ag.lastX = w.ox; ag.lastZ = w.oz; ag.hasLast = true;     // por defecto, donde lo dejó el script
        float dx = w.x - w.ox, dz = w.z - w.oz;
        float len = std::sqrt(dx * dx + dz * dz);
        if (len < 1e-4f) continue;
        if (len > cap) { const float k = cap / len; dx *= k; dz *= k; len = cap; }
        float nx = w.ox + dx, nz = w.oz + dz;
        // Si el agente ya está en un sitio prohibido (nace ahí, o un script lo dejó allí) la corrección no puede empeorar nada:
        // se acepta, o se quedaría apilado para siempre. Solo se anula/desliza cuando sale de un sitio permitido a uno prohibido.
        if (walkable && !walkable(nx, nz) && walkable(w.ox, w.oz)) {
            // desliza por un solo eje antes de rendirse
            if (std::fabs(dx) > 1e-4f && walkable(nx, w.oz)) { nz = w.oz; len = std::fabs(dx); }
            else if (std::fabs(dz) > 1e-4f && walkable(w.ox, nz)) { nx = w.ox; len = std::fabs(dz); }
            else { ++stats.reverted; continue; }
        }
        const Vertex3D &p = w.obj->getPosition();
        w.obj->setPosition(Vertex3D(nx, p.y, nz));
        ag.lastX = nx; ag.lastZ = nz;
        // Velocidad lógica coherente con el empujón: se quita la componente que choca contra la corrección,
        // para que el siguiente fotograma no vuelva a meterse en el vecino con una velocidad incompatible.
        {
            const sol::optional<double> ovx = w.obj->getScriptNumber("velX");
            const sol::optional<double> ovz = w.obj->getScriptNumber("velZ");
            if (ovx && ovz && len > 1e-4f) {
                const float ux = (nx - w.ox) / len, uz = (nz - w.oz) / len;   // dirección del empujón
                const float vin = (float) *ovx * ux + (float) *ovz * uz;       // velocidad a favor (+) o en contra (-)
                if (vin < 0.0f) {
                    // Quita la velocidad que va contra el empujon, pero con la rampa de frenado de una unidad (~14 u/s2), no de golpe:
                    // cortarla entera dejaba a una unidad a 5 u/s en 0 en un fotograma (los tirones medidos por BattleFeelTestScenario).
                    const float cut = std::min(-vin, kMaxBrakePerSec * dt);
                    w.obj->setScriptNumber("velX", *ovx + cut * ux);
                    w.obj->setScriptNumber("velZ", *ovz + cut * uz);
                }
            }
        }
        ++stats.moved;
        stats.maxPush = std::max(stats.maxPush, len);
    }
    stats.stepMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

// ── Geometría de puestos ─────────────────────────────────────────────────────────────────────────────

std::vector<CrowdSolver::Slot> CrowdSolver::ringSlots(float cx, float cz, float radius, int count, float startAngle)
{
    std::vector<Slot> out;
    if (count <= 0) return out;
    out.reserve(count);
    for (int k = 0; k < count; ++k) {
        const float a = startAngle + 2.0f * PI_F * (float) k / (float) count;
        out.push_back({ cx + std::cos(a) * radius, cz + std::sin(a) * radius });
    }
    return out;
}

std::vector<CrowdSolver::Slot> CrowdSolver::packedSlots(float cx, float cz, int count, float spacing, float dirX, float dirZ)
{
    std::vector<Slot> out;
    if (count <= 0 || spacing <= 0.0f) return out;
    float len = std::sqrt(dirX * dirX + dirZ * dirZ);
    if (len < 1e-4f) { dirX = 0.0f; dirZ = 1.0f; len = 1.0f; }
    dirX /= len; dirZ /= len;
    const float sideX = -dirZ, sideZ = dirX;     // fila delantera: a lo largo de "side"

    struct Cand { float lx, lz, d2, ang; };
    std::vector<Cand> cands;
    const int R = (int) std::ceil(std::sqrt((float) count)) + 2;
    for (int r = -R; r <= R; ++r) {
        for (int q = -R; q <= R; ++q) {
            const float lx = spacing * ((float) q + 0.5f * (float) r);
            const float lz = spacing * (0.8660254f * (float) r);
            cands.push_back({ lx, lz, lx * lx + lz * lz, std::atan2(lz, lx) });
        }
    }
    std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) {
        if (std::fabs(a.d2 - b.d2) > 1e-3f) return a.d2 < b.d2;
        return a.ang < b.ang;
    });
    out.reserve(count);
    for (int k = 0; k < count && k < (int) cands.size(); ++k) {
        out.push_back({ cx + sideX * cands[k].lx + dirX * cands[k].lz, cz + sideZ * cands[k].lx + dirZ * cands[k].lz });
    }
    return out;
}

std::vector<CrowdSolver::Slot> CrowdSolver::arcSlots(float tx, float tz, float fromX, float fromZ, float dist, float spacing, int count)
{
    std::vector<Slot> out;
    if (count <= 0 || spacing <= 0.0f) return out;
    dist = std::max(dist, 0.1f);
    float base = std::atan2(fromZ - tz, fromX - tx);
    if (std::fabs(fromX - tx) < 1e-4f && std::fabs(fromZ - tz) < 1e-4f) base = 0.0f;
    out.reserve(count);
    float r = dist;
    while ((int) out.size() < count) {
        const int perRing = std::max(1, (int) std::floor(2.0f * PI_F * r / spacing));
        const float step = 2.0f * PI_F / (float) perRing;
        // 0, +1, -1, +2, -2, ...
        for (int k = 0; k < perRing && (int) out.size() < count; ++k) {
            const int m = (k + 1) / 2;
            const float off = (k % 2 == 1 ? 1.0f : -1.0f) * (float) m * step;
            const float a = base + (k == 0 ? 0.0f : off);
            out.push_back({ tx + std::cos(a) * r, tz + std::sin(a) * r });
        }
        r += spacing;
    }
    return out;
}

std::vector<int> CrowdSolver::assignSlots(const std::vector<Slot> &from, const std::vector<Slot> &slots)
{
    const int n = (int) from.size(), m = (int) slots.size();
    std::vector<int> result(n, -1);
    if (n == 0 || m == 0) return result;

    // Voraz global: los pares unidad-puesto mas cortos primero. Con grupos grandes ordenar los n*m pares era lo caro (1000 unidades: un
    // millon de pares, ~75 ms en un solo frame al dar la orden). Cada unidad aporta solo sus CANDIDATES puestos mas cercanos; las pocas que
    // se quedan sin puesto porque se los quitaron todos toman despues el libre mas cercano. Por debajo de EXACT_PAIRS, todos los pares.
    constexpr size_t EXACT_PAIRS = 40000;
    constexpr int CANDIDATES = 24;
    struct Pair { float d2; int i, j; };
    std::vector<Pair> pairs;
    const bool exact = (size_t) n * (size_t) m <= EXACT_PAIRS;
    const int k = exact ? m : std::min(m, CANDIDATES);
    pairs.reserve((size_t) n * (size_t) k);
    std::vector<Pair> row((size_t) m);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < m; ++j) {
            const float dx = from[i].x - slots[j].x, dz = from[i].z - slots[j].z;
            row[j] = { dx * dx + dz * dz, i, j };
        }
        if (k < m) std::nth_element(row.begin(), row.begin() + k, row.end(), [](const Pair &a, const Pair &b) { return a.d2 < b.d2; });
        pairs.insert(pairs.end(), row.begin(), row.begin() + k);
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.d2 < b.d2; });
    std::vector<char> usedSlot(m, 0);
    int left = std::min(n, m);
    for (const Pair &p : pairs) {
        if (left == 0) break;
        if (result[p.i] >= 0 || usedSlot[p.j]) continue;
        result[p.i] = p.j;
        usedSlot[p.j] = 1;
        --left;
    }
    for (int i = 0; i < n && left > 0; ++i) {
        if (result[i] >= 0) continue;
        int best = -1;
        float bestD = 0.0f;
        for (int j = 0; j < m; ++j) {
            if (usedSlot[j]) continue;
            const float dx = from[i].x - slots[j].x, dz = from[i].z - slots[j].z;
            const float d2 = dx * dx + dz * dz;
            if (best < 0 || d2 < bestD) { best = j; bestD = d2; }
        }
        if (best < 0) break;
        result[i] = best;
        usedSlot[best] = 1;
        --left;
    }
    return result;
}
