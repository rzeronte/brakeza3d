/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETRANDOM_H
#define BRAKEZA3D_NETRANDOM_H

#include <cstdint>

namespace Net {

// RNG de sesión (PCG32): misma semilla => misma secuencia en todas las máquinas, sin depender de la libc.
// Lo que afecte a la simulación en red debe usar este y no math.random.
class NetRandom {
    uint64_t state = 0x853c49e6748fea9bull;
    uint64_t inc = 0xda3e39cb94b95bdbull;
    uint64_t seedValue = 0;
public:
    void seed(uint64_t s)
    {
        seedValue = s;
        state = 0;
        inc = (s << 1u) | 1u;
        next();
        state += 0x853c49e6748fea9bull ^ s;
        next();
    }

    uint32_t next()
    {
        const uint64_t old = state;
        state = old * 6364136223846793005ull + inc;
        const uint32_t xorshifted = static_cast<uint32_t>(((old >> 18u) ^ old) >> 27u);
        const uint32_t rot = static_cast<uint32_t>(old >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((-rot) & 31));
    }

    double nextDouble()                 { return next() * (1.0 / 4294967296.0); }   // [0, 1)

    // Entero en [lo, hi] sin sesgo de módulo
    int64_t range(int64_t lo, int64_t hi)
    {
        if (hi <= lo) return lo;
        const uint64_t span = static_cast<uint64_t>(hi - lo) + 1u;
        if (span > 0xFFFFFFFFull) return lo + static_cast<int64_t>(nextDouble() * static_cast<double>(span));
        const uint32_t s = static_cast<uint32_t>(span);
        const uint32_t threshold = static_cast<uint32_t>(-s) % s;
        uint32_t r;
        do { r = next(); } while (r < threshold);
        return lo + static_cast<int64_t>(r % s);
    }

    [[nodiscard]] uint64_t getSeed() const { return seedValue; }
};

} // namespace Net

#endif //BRAKEZA3D_NETRANDOM_H
