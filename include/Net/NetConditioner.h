/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETCONDITIONER_H
#define BRAKEZA3D_NETCONDITIONER_H

#include <memory>
#include <random>
#include <array>
#include <deque>
#include <map>
#include "ITransport.h"

namespace Net {

struct ConditionerSettings {
    float lagMs = 0.f;      // latencia añadida al RTT: la mitad al enviar y la mitad al recibir
    float jitterMs = 0.f;   // variación aleatoria +/- sobre cada mitad
    float lossPct = 0.f;    // 0..100

    [[nodiscard]] bool active() const { return lagMs > 0.f || jitterMs > 0.f || lossPct > 0.f; }
};

struct ConditionerStats {
    uint64_t dropped = 0;           // paquetes no fiables descartados
    uint64_t retransmitted = 0;     // paquetes fiables "perdidos" que llegan con el retraso de un reenvío
};

// Decorador de ITransport que empeora la red a propósito: latencia, jitter y pérdida.
// - La pérdida se sortea por fragmento del transporte (kTransportFragmentBytes): un paquete grande se pierde más.
// - Canales no fiables: la pérdida descarta el paquete (si cabe en un fragmento; si no, va como fiable, igual que en ENet).
// - Canales fiables: un paquete "perdido" llega igual, pero con el retraso de un reenvío (lo que haría ENet), y
//   retiene a los que van detrás en el mismo canal (bloqueo de cabeza de cola, como en la red real).
// El orden por canal se conserva siempre: el jitter nunca adelanta un paquete a otro del mismo canal.
class NetConditioner : public ITransport {
    struct Pending {
        double deliverAtMs = 0;
        ConnectionId conn = kInvalidConnection;
        TransportEvent event;
    };

    std::unique_ptr<ITransport> inner;
    ConditionerSettings settings;
    ConditionerStats stats;
    std::mt19937 rng;
    std::deque<Pending> outgoing;
    std::deque<Pending> incoming;
    // Último instante de entrega por (conexión, canal) y sentido: mantiene el orden
    std::map<std::pair<ConnectionId, int>, double> lastOut, lastIn;

    double scheduleMs(std::map<std::pair<ConnectionId, int>, double> &last, ConnectionId conn, Channel channel, size_t size, bool &drop);
    void releaseOutgoing(double now);
    static double nowMs();
public:
    explicit NetConditioner(std::unique_ptr<ITransport> inner, ConditionerSettings settings = {});

    void setSettings(const ConditionerSettings &s) { settings = s; }
    [[nodiscard]] const ConditionerSettings &getSettings() const { return settings; }
    [[nodiscard]] const ConditionerStats &getStats() const { return stats; }

    bool listen(uint16_t port, size_t maxConnections) override        { return inner->listen(port, maxConnections); }
    bool connect(const std::string &host, uint16_t port) override       { return inner->connect(host, port); }
    void disconnect(ConnectionId conn) override;
    void shutdown() override;

    void send(ConnectionId conn, Channel channel, const uint8_t *data, size_t size) override;
    void poll(std::vector<TransportEvent> &out) override;
    void flush() override;

    [[nodiscard]] uint32_t roundTripMs(ConnectionId conn) const override { return inner->roundTripMs(conn); }
    [[nodiscard]] float packetLoss(ConnectionId conn) const override     { return inner->packetLoss(conn); }
    [[nodiscard]] const char *name() const override                      { return inner->name(); }
};

} // namespace Net

#endif //BRAKEZA3D_NETCONDITIONER_H
