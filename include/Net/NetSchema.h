/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETSCHEMA_H
#define BRAKEZA3D_NETSCHEMA_H

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include "NetWriter.h"

namespace Net {

// Campos con tipo de comandos y entidades replicadas. Se declaran como texto "nombre:tipo", tipos:
//   u8 u16 u32 i32 f32 bool str, q:min:max:bits (float cuantizado a `bits` bits en [min, max])
// Cada valor numérico se guarda en la red como un entero de 32 bits ("valor de cable"): así el delta de un snapshot
// compara enteros y la cuantización es la misma en todas las máquinas.
enum class FieldType : uint8_t { U8, U16, U32, I32, F32, Bool, Str, Quant };

struct FieldDef {
    std::string name;
    FieldType type = FieldType::U8;
    float min = 0.f, max = 1.f;
    int bits = 16;

    [[nodiscard]] int wireBits() const
    {
        switch (type) {
            case FieldType::U8:    return 8;
            case FieldType::U16:   return 16;
            case FieldType::Bool:  return 1;
            case FieldType::Quant: return bits;
            default:               return 32;
        }
    }
    [[nodiscard]] bool interpolates() const { return type == FieldType::F32 || type == FieldType::Quant; }

    [[nodiscard]] uint32_t toWire(double v) const
    {
        switch (type) {
            case FieldType::U8:    return static_cast<uint32_t>(std::clamp(v, 0.0, 255.0));
            case FieldType::U16:   return static_cast<uint32_t>(std::clamp(v, 0.0, 65535.0));
            case FieldType::U32:   return static_cast<uint32_t>(std::clamp(v, 0.0, 4294967295.0));
            case FieldType::I32:   return static_cast<uint32_t>(static_cast<int32_t>(std::clamp(v, -2147483648.0, 2147483647.0)));
            case FieldType::F32: {
                const float f = static_cast<float>(v);
                uint32_t u;
                std::memcpy(&u, &f, sizeof(u));
                return u;
            }
            case FieldType::Bool:  return v != 0.0 ? 1u : 0u;
            case FieldType::Quant: {
                const uint32_t maxValue = bits >= 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
                const double t = (std::clamp(v, static_cast<double>(min), static_cast<double>(max)) - min) / (max - min);
                return static_cast<uint32_t>(std::lround(t * maxValue));
            }
            default:               return 0;
        }
    }

    [[nodiscard]] double fromWire(uint32_t w) const
    {
        switch (type) {
            case FieldType::I32:   return static_cast<double>(static_cast<int32_t>(w));
            case FieldType::F32: {
                float f;
                std::memcpy(&f, &w, sizeof(f));
                return f;
            }
            case FieldType::Quant: {
                const uint32_t maxValue = bits >= 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
                return min + (max - min) * (static_cast<double>(w) / maxValue);
            }
            default:               return static_cast<double>(w);
        }
    }

    // Cuantiza un valor tal como llegaría al otro lado (lo que conviene simular para predecir igual que el servidor)
    [[nodiscard]] double roundTrip(double v) const { return fromWire(toWire(v)); }
};

inline bool ParseFieldSpec(const std::string &spec, FieldDef &out)
{
    std::vector<std::string> parts;
    size_t start = 0;
    while (true) {
        const size_t pos = spec.find(':', start);
        parts.push_back(spec.substr(start, pos == std::string::npos ? std::string::npos : pos - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    if (parts.size() < 2 || parts[0].empty()) return false;
    out.name = parts[0];
    const std::string &t = parts[1];
    if (t == "u8") out.type = FieldType::U8;
    else if (t == "u16") out.type = FieldType::U16;
    else if (t == "u32") out.type = FieldType::U32;
    else if (t == "i32") out.type = FieldType::I32;
    else if (t == "f32") out.type = FieldType::F32;
    else if (t == "bool") out.type = FieldType::Bool;
    else if (t == "str") out.type = FieldType::Str;
    else if (t == "q") {
        if (parts.size() != 5) return false;
        out.type = FieldType::Quant;
        try {
            out.min = std::stof(parts[2]);
            out.max = std::stof(parts[3]);
            out.bits = std::stoi(parts[4]);
        } catch (...) { return false; }
        if (out.bits < 1 || out.bits > 32 || !(out.max > out.min)) return false;
    } else return false;
    return true;
}

inline void WriteWire(NetWriter &w, const FieldDef &f, uint32_t value) { w.writeBits(value, f.wireBits()); }
inline uint32_t ReadWire(NetReader &r, const FieldDef &f)              { return r.readBits(f.wireBits()); }

// Tipo de entidad replicada: sus campos y, opcionalmente, cuáles son su posición (relevancia por distancia)
struct EntityTypeDef {
    std::string name;
    std::vector<FieldDef> fields;
    int posX = -1, posY = -1, posZ = -1;   // índices de campo (-1 = no tiene)
};

} // namespace Net

#endif //BRAKEZA3D_NETSCHEMA_H
