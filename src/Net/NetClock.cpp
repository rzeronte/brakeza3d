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
#include "../../include/Net/NetClock.h"

namespace Net {

namespace { constexpr size_t kMaxSamples = 16; }

int64_t NetClock::localUs()
{
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

void NetClock::addSample(int64_t sentLocalUs, int64_t remoteUs, int64_t receivedLocalUs)
{
    if (receivedLocalUs < sentLocalUs) return;
    const int64_t rtt = receivedLocalUs - sentLocalUs;
    // El remoto contestó, en promedio, a mitad del viaje
    const int64_t offset = remoteUs - (sentLocalUs + rtt / 2);
    samples.push_back({ offset, static_cast<uint32_t>(rtt) });
    if (samples.size() > kMaxSamples) samples.pop_front();

    const Sample *best = &samples.front();
    for (const auto &s : samples) if (s.rttUs < best->rttUs) best = &s;
    offsetUs = best->offsetUs;
    synced = true;
}

} // namespace Net
