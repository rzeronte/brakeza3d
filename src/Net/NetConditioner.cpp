/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <chrono>
#include <algorithm>
#include <cmath>
#include "../../include/Net/NetConditioner.h"

namespace Net {

NetConditioner::NetConditioner(std::unique_ptr<ITransport> innerTransport, ConditionerSettings s)
:
    inner(std::move(innerTransport)),
    settings(s),
    rng(std::random_device{}())
{
}

double NetConditioner::nowMs()
{
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

double NetConditioner::scheduleMs(std::map<std::pair<ConnectionId, int>, double> &last, ConnectionId conn, Channel channel,
                                  size_t size, bool &drop)
{
    drop = false;
    const double now = nowMs();
    double delay = settings.lagMs * 0.5;
    if (settings.jitterMs > 0.f) {
        std::uniform_real_distribution<double> j(-settings.jitterMs * 0.5, settings.jitterMs * 0.5);
        delay += j(rng);
    }
    if (settings.lossPct > 0.f) {
        // La pérdida es por fragmento del transporte: un paquete de n fragmentos se pierde si se pierde cualquiera.
        // Los no fiables de más de un fragmento ENet los manda fiables (llegan, pero tarde y en orden).
        const size_t fragments = std::max<size_t>(1, (size + kTransportFragmentBytes - 1) / kTransportFragmentBytes);
        const double lossAny = 100.0 * (1.0 - std::pow(1.0 - settings.lossPct / 100.0, static_cast<double>(fragments)));
        const bool reliable = DeliveryFor(channel) == Delivery::Reliable || fragments > 1;
        std::uniform_real_distribution<double> p(0.0, 100.0);
        if (p(rng) < lossAny) {
            if (reliable) {
                // El emisor no recibe el ACK y reenvía: llega aproximadamente un RTT más tarde
                delay += std::max(2.0 * settings.lagMs, 40.0);
                stats.retransmitted++;
            } else {
                drop = true;
                stats.dropped++;
                return 0;
            }
        }
    }
    delay = std::max(0.0, delay);
    double at = now + delay;
    auto key = std::make_pair(conn, static_cast<int>(channel));
    auto it = last.find(key);
    if (it != last.end() && at < it->second) at = it->second;   // nunca adelanta a uno anterior del mismo canal
    last[key] = at;
    return at;
}

void NetConditioner::send(ConnectionId conn, Channel channel, const uint8_t *data, size_t size)
{
    if (!settings.active() && outgoing.empty()) {
        inner->send(conn, channel, data, size);
        return;
    }
    bool drop = false;
    double at = scheduleMs(lastOut, conn, channel, size, drop);
    if (drop) return;
    Pending p;
    p.deliverAtMs = at;
    p.conn = conn;
    p.event.channel = channel;
    p.event.data.assign(data, data + size);
    outgoing.push_back(std::move(p));
}

void NetConditioner::releaseOutgoing(double now)
{
    // Por canal ya van en orden; entre canales distintos no importa, así que se recorre la cola entera
    for (auto it = outgoing.begin(); it != outgoing.end(); ) {
        if (it->deliverAtMs <= now) {
            inner->send(it->conn, it->event.channel, it->event.data.data(), it->event.data.size());
            it = outgoing.erase(it);
        } else {
            ++it;
        }
    }
}

void NetConditioner::poll(std::vector<TransportEvent> &out)
{
    const double now = nowMs();
    releaseOutgoing(now);

    std::vector<TransportEvent> raw;
    inner->poll(raw);
    for (auto &e : raw) {
        if (e.type != TransportEventType::Received) {
            // Conexión/desconexión: detrás de lo que ya estuviera en camino desde esa conexión
            double at = now;
            for (auto &p : incoming) if (p.conn == e.conn) at = std::max(at, p.deliverAtMs);
            Pending p;
            p.deliverAtMs = at;
            p.conn = e.conn;
            p.event = std::move(e);
            incoming.push_back(std::move(p));
            continue;
        }
        if (!settings.active() && incoming.empty()) {
            out.push_back(std::move(e));
            continue;
        }
        bool drop = false;
        double at = scheduleMs(lastIn, e.conn, e.channel, e.data.size(), drop);
        if (drop) continue;
        Pending p;
        p.deliverAtMs = at;
        p.conn = e.conn;
        p.event = std::move(e);
        incoming.push_back(std::move(p));
    }

    std::stable_sort(incoming.begin(), incoming.end(), [](const Pending &a, const Pending &b) { return a.deliverAtMs < b.deliverAtMs; });
    while (!incoming.empty() && incoming.front().deliverAtMs <= now) {
        out.push_back(std::move(incoming.front().event));
        incoming.pop_front();
    }
}

void NetConditioner::flush()
{
    releaseOutgoing(nowMs());
    inner->flush();
}

void NetConditioner::disconnect(ConnectionId conn)
{
    inner->disconnect(conn);
}

void NetConditioner::shutdown()
{
    // Lo que quedaba en camino se manda ya: el aviso de salida no debe perderse por el retraso simulado
    for (auto &p : outgoing) inner->send(p.conn, p.event.channel, p.event.data.data(), p.event.data.size());
    outgoing.clear();
    incoming.clear();
    lastOut.clear();
    lastIn.clear();
    inner->shutdown();
}

} // namespace Net
