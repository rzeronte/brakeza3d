/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETCLOCK_H
#define BRAKEZA3D_NETCLOCK_H

#include <cstdint>
#include <deque>

namespace Net {

// Reloj de red: en el host es el reloj local; en el cliente es el del host estimado con los pong (NTP simplificado).
// Se queda con la muestra de menor RTT de las últimas N: la que menos error de asimetría trae.
class NetClock {
    struct Sample { int64_t offsetUs; uint32_t rttUs; };
    std::deque<Sample> samples;
    int64_t offsetUs = 0;
    bool synced = false;
public:
    static int64_t localUs();   // reloj monótono local en microsegundos

    void reset()                                    { samples.clear(); offsetUs = 0; synced = false; }
    // Muestra de un pong: hora local de envío del ping, hora del remoto al contestar y hora local de llegada
    void addSample(int64_t sentLocalUs, int64_t remoteUs, int64_t receivedLocalUs);

    [[nodiscard]] int64_t nowUs() const             { return localUs() + offsetUs; }
    [[nodiscard]] int64_t getOffsetUs() const       { return offsetUs; }
    [[nodiscard]] bool isSynced() const             { return synced; }
};

} // namespace Net

#endif //BRAKEZA3D_NETCLOCK_H
