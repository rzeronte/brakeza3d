/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <cstring>
#include <cmath>
#include <algorithm>
#include "../../include/Net/NetWriter.h"

namespace Net {

void NetWriter::writeBits(uint32_t value, int bits)
{
    if (bits <= 0) return;
    if (bits > 32) bits = 32;
    const uint64_t mask = bits == 32 ? 0xFFFFFFFFull : ((1ull << bits) - 1ull);
    scratch |= (static_cast<uint64_t>(value) & mask) << scratchBits;
    scratchBits += bits;
    while (scratchBits >= 8) {
        buffer.push_back(static_cast<uint8_t>(scratch & 0xFF));
        scratch >>= 8;
        scratchBits -= 8;
    }
}

void NetWriter::writeVarU32(uint32_t v)
{
    while (v >= 0x80) {
        writeBits((v & 0x7F) | 0x80, 8);
        v >>= 7;
    }
    writeBits(v, 8);
}

void NetWriter::writeFloat(float v)
{
    uint32_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    writeU32(bits);
}

void NetWriter::writeQuantized(float v, float min, float max, int bits)
{
    if (bits <= 0 || bits > 32 || max <= min) return;
    const double range = static_cast<double>(max) - static_cast<double>(min);
    const double steps = bits == 32 ? 4294967295.0 : static_cast<double>((1ull << bits) - 1ull);
    const double clamped = std::clamp(static_cast<double>(v), static_cast<double>(min), static_cast<double>(max));
    writeBits(static_cast<uint32_t>(std::llround((clamped - min) / range * steps)), bits);
}

void NetWriter::writeString(const std::string &s)
{
    writeVarU32(static_cast<uint32_t>(s.size()));
    for (char c : s) writeU8(static_cast<uint8_t>(c));
}

void NetWriter::writeBlob(const std::vector<uint8_t> &bytes)
{
    writeVarU32(static_cast<uint32_t>(bytes.size()));
    for (uint8_t b : bytes) writeU8(b);
}

void NetWriter::alignToByte()
{
    if (scratchBits > 0) writeBits(0, 8 - scratchBits);
}

const std::vector<uint8_t> &NetWriter::finish()
{
    alignToByte();
    return buffer;
}

uint32_t NetReader::readBits(int bits)
{
    if (bits <= 0) return 0;
    if (bits > 32) bits = 32;
    if (overflow || bitPos + static_cast<size_t>(bits) > size * 8) {
        overflow = true;
        return 0;
    }
    uint64_t value = 0;
    for (int i = 0; i < bits; ) {
        const size_t byte = bitPos >> 3;
        const int offset = static_cast<int>(bitPos & 7);
        const int take = std::min(8 - offset, bits - i);
        const uint64_t chunk = (static_cast<uint64_t>(data[byte]) >> offset) & ((1ull << take) - 1ull);
        value |= chunk << i;
        i += take;
        bitPos += static_cast<size_t>(take);
    }
    return static_cast<uint32_t>(value);
}

uint32_t NetReader::readVarU32()
{
    uint32_t result = 0;
    for (int shift = 0; shift < 35; shift += 7) {
        const uint32_t b = readBits(8);
        if (overflow) return 0;
        result |= (b & 0x7F) << shift;
        if ((b & 0x80) == 0) return result;
    }
    overflow = true;   // más de 5 grupos: dato corrupto
    return 0;
}

float NetReader::readFloat()
{
    const uint32_t bits = readU32();
    float v;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

float NetReader::readQuantized(float min, float max, int bits)
{
    if (bits <= 0 || bits > 32 || max <= min) return min;
    const double steps = bits == 32 ? 4294967295.0 : static_cast<double>((1ull << bits) - 1ull);
    const double q = readBits(bits);
    return static_cast<float>(min + q / steps * (static_cast<double>(max) - static_cast<double>(min)));
}

std::string NetReader::readString(size_t maxLength)
{
    const uint32_t len = readVarU32();
    if (overflow || len > maxLength || static_cast<size_t>(len) * 8 > bitsRemaining()) {
        overflow = true;
        return {};
    }
    std::string s;
    s.reserve(len);
    for (uint32_t i = 0; i < len; i++) s.push_back(static_cast<char>(readU8()));
    return s;
}

std::vector<uint8_t> NetReader::readBlob(size_t maxLength)
{
    const uint32_t len = readVarU32();
    if (overflow || len > maxLength || static_cast<size_t>(len) * 8 > bitsRemaining()) {
        overflow = true;
        return {};
    }
    std::vector<uint8_t> out(len);
    for (uint32_t i = 0; i < len; i++) out[i] = readU8();
    return out;
}

void NetReader::alignToByte()
{
    const size_t rem = bitPos & 7;
    if (rem != 0) bitPos = std::min(size * 8, bitPos + (8 - rem));
}

} // namespace Net
