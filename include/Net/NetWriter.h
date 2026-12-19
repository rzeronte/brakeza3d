/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETWRITER_H
#define BRAKEZA3D_NETWRITER_H

#include <cstdint>
#include <string>
#include <vector>

namespace Net {

// Escritor de bits para la carga de datos del juego (comandos, snapshots): va dentro de los mensajes del motor como
// [ubyte]. Sin esquema: el juego escribe y lee en el mismo orden. Little-endian a nivel de bit.
class NetWriter {
    std::vector<uint8_t> buffer;
    uint64_t scratch = 0;
    int scratchBits = 0;
public:
    void writeBits(uint32_t value, int bits);            // 1..32 bits
    void writeBool(bool v)                               { writeBits(v ? 1u : 0u, 1); }
    void writeU8(uint8_t v)                              { writeBits(v, 8); }
    void writeU16(uint16_t v)                            { writeBits(v, 16); }
    void writeU32(uint32_t v)                            { writeBits(v, 32); }
    void writeI32(int32_t v)                             { writeU32(static_cast<uint32_t>(v)); }
    void writeVarU32(uint32_t v);                        // 7 bits por grupo: valores pequeños ocupan poco
    void writeFloat(float v);
    void writeQuantized(float v, float min, float max, int bits);   // v se recorta a [min, max]
    void writeString(const std::string &s);              // longitud VarU32 + bytes
    void writeBlob(const std::vector<uint8_t> &bytes);   // longitud VarU32 + bytes
    void writeU64(uint64_t v)                            { writeU32(static_cast<uint32_t>(v)); writeU32(static_cast<uint32_t>(v >> 32)); }
    void alignToByte();

    // Cierra el último byte parcial y devuelve el buffer
    const std::vector<uint8_t> &finish();
    [[nodiscard]] size_t bitsWritten() const             { return buffer.size() * 8 + scratchBits; }
};

class NetReader {
    const uint8_t *data;
    size_t size;
    size_t bitPos = 0;
    bool overflow = false;
public:
    NetReader(const uint8_t *data, size_t size) : data(data), size(size) {}

    uint32_t readBits(int bits);
    bool readBool()                                      { return readBits(1) != 0; }
    uint8_t readU8()                                     { return static_cast<uint8_t>(readBits(8)); }
    uint16_t readU16()                                   { return static_cast<uint16_t>(readBits(16)); }
    uint32_t readU32()                                   { return readBits(32); }
    int32_t readI32()                                    { return static_cast<int32_t>(readU32()); }
    uint32_t readVarU32();
    float readFloat();
    float readQuantized(float min, float max, int bits);
    std::string readString(size_t maxLength = 4096);
    std::vector<uint8_t> readBlob(size_t maxLength = 65536);
    uint64_t readU64()                                   { const uint64_t lo = readU32(); return lo | (static_cast<uint64_t>(readU32()) << 32); }
    void alignToByte();

    // true si se intentó leer más allá del final: todo lo leído desde entonces es 0 y el mensaje debe descartarse
    [[nodiscard]] bool hasOverflow() const               { return overflow; }
    [[nodiscard]] size_t byteSize() const                { return size; }
    [[nodiscard]] size_t bitsRemaining() const           { return size * 8 > bitPos ? size * 8 - bitPos : 0; }
};

} // namespace Net

#endif //BRAKEZA3D_NETWRITER_H
