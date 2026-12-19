/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETTYPES_H
#define BRAKEZA3D_NETTYPES_H

#include <cstdint>
#include <cstddef>

// Tipos base de la red del motor. No saben nada del juego ni del modelo de sincronización.
namespace Net {

using NetTick      = uint32_t;   // tick global de simulación (a 60 Hz da para más de dos años)
using PeerId       = uint16_t;   // 0 = host/servidor, 1.. = clientes
using NetId        = uint32_t;   // identidad de red de una entidad (Object3D::id no es reproducible entre máquinas)
using ConnectionId = uint32_t;   // conexión del transporte (L0); la sesión la traduce a PeerId

constexpr PeerId       kInvalidPeer       = 0xFFFF;
constexpr PeerId       kHostPeer          = 0;
constexpr NetId        kInvalidNetId      = 0;
constexpr ConnectionId kInvalidConnection = 0;

// Versión del protocolo del motor (Hello/Welcome...). Subirla cuando cambie net_protocol.fbs de forma incompatible.
constexpr uint32_t kProtocolVersion = 3;

// Tamaño máximo de un paquete aceptado: lo que exceda se descarta antes de verificarlo
constexpr size_t kMaxPacketSize = 64 * 1024;

enum class Channel : uint8_t {
    Control   = 0,   // handshake, ping, peers          (fiable)
    Commands  = 1,   // comandos por tick                (fiable)
    Snapshots = 2,   // estado del servidor              (no fiable, sin orden: cada parte lleva su tick)
    Events    = 3,   // sucesos puntuales del juego      (fiable)
    Chat      = 4,   // chat y lobby                     (fiable)
    Inputs    = 5,   // inputs de cliente redundantes    (no fiable, secuenciado)
};
constexpr int kChannelCount = 6;

enum class Delivery : uint8_t {
    Reliable,              // ordenado y garantizado
    UnreliableSequenced,   // puede perderse; nunca llega uno más viejo que el último entregado
    Unreliable,            // puede perderse y llegar desordenado (las partes de un snapshot: perder una no tira las demás)
};

inline Delivery DeliveryFor(Channel c)
{
    if (c == Channel::Snapshots) return Delivery::Unreliable;
    return c == Channel::Inputs ? Delivery::UnreliableSequenced : Delivery::Reliable;
}

// Bytes de un fragmento del transporte (ENet trocea lo que pasa de su MTU, unos 1400 bytes con cabeceras). Un paquete
// no fiable más grande que esto ENet lo manda troceado y fiable: así lo imita también el NetConditioner.
constexpr size_t kTransportFragmentBytes = 1200;

inline const char *ChannelName(int c)
{
    switch (c) {
        case 0: return "Control";
        case 1: return "Commands";
        case 2: return "Snapshots";
        case 3: return "Events";
        case 4: return "Chat";
        case 5: return "Inputs";
        default: return "?";
    }
}

// Modelo de sincronización anunciado en el Welcome. Las fases 0 y 1 solo usan None.
enum class SyncModelKind : uint8_t { None = 0, Lockstep = 1, ServerAuth = 2, Rollback = 3 };

inline const char *SyncModelName(SyncModelKind k)
{
    switch (k) {
        case SyncModelKind::Lockstep:   return "lockstep";
        case SyncModelKind::ServerAuth: return "server_auth";
        case SyncModelKind::Rollback:   return "rollback";
        default:                        return "none";
    }
}

} // namespace Net

#endif //BRAKEZA3D_NETTYPES_H
