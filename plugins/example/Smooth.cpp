// Ejemplo de plugin con dos clases propias y un tipo del motor:
//   Noise  - ruido de valor suave 1D/2D (movimientos organicos, temblores, viento)
//   Spring - muelle amortiguado que sigue a un objetivo; trabaja con Vertex3D, que es del motor
//
//   powershell plugins/build_plugin.ps1 plugins/example/Smooth.cpp
// Uso desde Lua: plugins/example/smooth_demo.lua
#include <cmath>
#include <cstdint>

#include "../../include/LUA/BrakezaPlugin.h"
#include "../../include/3D/Vertex3D.h"

class Noise {
public:
    explicit Noise(int seed = 1) : seed(static_cast<uint32_t>(seed)) {}

    // Valor en [-1, 1], continuo: dos x cercanas dan valores cercanos
    float get1D(float x) const { return smooth(x, 0.0f); }
    float get2D(float x, float y) const { return smooth(x, y); }

private:
    uint32_t seed;

    float lattice(int ix, int iy) const {
        uint32_t h = static_cast<uint32_t>(ix) * 374761393u + static_cast<uint32_t>(iy) * 668265263u + seed * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return static_cast<float>(h & 0xFFFFu) / 32767.5f - 1.0f;
    }

    float smooth(float x, float y) const {
        int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
        float fx = x - ix, fy = y - iy;
        float ux = fx * fx * (3.0f - 2.0f * fx), uy = fy * fy * (3.0f - 2.0f * fy);
        float a = lattice(ix, iy),     b = lattice(ix + 1, iy);
        float c = lattice(ix, iy + 1), d = lattice(ix + 1, iy + 1);
        return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy;
    }
};

class Spring {
public:
    Spring(float stiffness, float damping) : k(stiffness), c(damping) {}

    void reset(const Vertex3D &p) { pos = p; vx = vy = vz = 0; }

    // Avanza dt segundos hacia target y devuelve la posicion suavizada
    Vertex3D step(const Vertex3D &target, float dt) {
        vx += ((target.x - pos.x) * k - vx * c) * dt;
        vy += ((target.y - pos.y) * k - vy * c) * dt;
        vz += ((target.z - pos.z) * k - vz * c) * dt;
        pos = Vertex3D(pos.x + vx * dt, pos.y + vy * dt, pos.z + vz * dt);
        return pos;
    }

private:
    float k, c;
    Vertex3D pos = Vertex3D(0, 0, 0);
    float vx = 0, vy = 0, vz = 0;
};

BZ_PLUGIN_INFO("Smooth", "1.0", "Brakeza3D", "Example plugin: Noise (smooth value noise) and Spring (damped spring on Vertex3D)");

BZ_PLUGIN(lua)
{
    lua.new_usertype<Noise>(
        "Noise",
        sol::constructors<Noise(), Noise(int)>(),
        "get1D", &Noise::get1D,
        "get2D", &Noise::get2D
    );

    lua.new_usertype<Spring>(
        "Spring",
        sol::constructors<Spring(float, float)>(),
        "reset", &Spring::reset,
        "step", &Spring::step
    );
}
