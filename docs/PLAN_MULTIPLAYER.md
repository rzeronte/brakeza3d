# Plan de multijugador — Brakeza3D

Fecha: 2026-12-16
Rama: `feature/multiplayer` (sale de `master`)
Alcance: red en el motor, independiente del género del juego y del modelo de sincronización.

## Objetivo

Que cualquier proyecto de Brakeza (un shooter, un RTS, un juego de cartas, un juego de lucha) pueda tener
partidas en red sin que el motor sepa qué juego es ni cómo se sincroniza. El juego describe **qué** se
sincroniza (comandos y estado); el motor ofrece **cómo** se transporta y se reconcilia, con modelos de
sincronización intercambiables.

Tecnología:

- **ENet** (lsalzman/enet 1.3.18) para el transporte UDP con canales fiables y no fiables.
- **FlatBuffers** (25.12.19) para el protocolo del propio motor: handshake, ping, lista de peers, chat y el
  sobre de cada mensaje. Todo paquete entrante se valida con `flatbuffers::Verifier`.
- La carga de datos del juego (comandos, snapshots) **no** va en FlatBuffers: va como `[ubyte]` escrito con
  un escritor de bits propio (`NetWriter` / `NetReader`), más compacto y sin esquema por juego.

Alternativas consideradas: GameNetworkingSockets (más completo, pero arrastra protobuf y OpenSSL),
yojimbo (bueno, pero impone su propio modelo de mensajes), Cap'n Proto / protobuf (más pesados que
FlatBuffers para un protocolo pequeño). ENet + FlatBuffers son dos dependencias pequeñas, en C/C++ puro,
que se pueden vendorizar como LuaJIT, Tracy o miniaudio.

## Arquitectura en cinco capas

Cada capa solo conoce la de debajo.

| Capa | Qué hace | Piezas |
|------|----------|--------|
| L0 Transporte | Enviar y recibir bytes por canal | `ITransport`, `EnetTransport`, `LoopbackTransport`, decorador `NetConditioner` (latencia, jitter, pérdida) |
| L1 Sesión | Conexión con versión de protocolo, peers, ping, reloj de red, canales, chat | `NetSession`, `NetClock`, esquema `net_protocol.fbs` |
| L2 Replicación genérica | Identidad de red, registro de entidades, colas de comandos por tick, snapshots | `NetId`, `NetEntityRegistry`, `NetWriter`/`NetReader` |
| L3 Modelo de sincronización | Intercambiable: lockstep, servidor autoritativo, rollback | `ISyncModel` |
| L4 Juego | Comandos, esquema de estado, `simulate(tick, cmds)`; opcional guardar/cargar estado y checksum | `INetSimulation` (C++) o callbacks Lua |

### Canales

| Canal | Uso | Entrega |
|-------|-----|---------|
| 0 Control | Handshake, ping, peers | Fiable |
| 1 Comandos | Entradas/órdenes por tick | Fiable (lockstep) o redundante no fiable (rollback) |
| 2 Snapshots | Estado del servidor | No fiable secuenciado |
| 3 Eventos | Sucesos puntuales del juego | Fiable |
| 4 Chat/lobby | Chat, listas de sala | Fiable |

### Tick y paso fijo

- Tick global numerado `uint32`. A 60 Hz da para más de dos años de partida.
- El paso fijo es **opcional**: un acumulador con el tiempo real del frame (no el escalado por `timeScale`),
  `tickRate` configurable, `maxTicksPerFrame` contra la espiral de la muerte y `alpha = acumulador / dt`
  para interpolar el render entre ticks.
- Durante un tick, `brakeza:getDeltaTime()` devuelve el `dt` exacto del tick (reutiliza el override de
  delta que ya usan los scripts con `ticks_per_second`).
- Callback Lua nuevo `onNetTick(tick, commands)` en los scripts globales. El `onUpdate` de siempre sigue
  igual: el juego decide qué va en el tick (simulación) y qué va en el frame (presentación).

### Identidad de red

- `NetId` (`uint32`) propio. `Object3D::id` no sirve: depende del orden de carga y no es igual en dos
  máquinas.
- `NetEntityRegistry` mapea `NetId -> Object3D*` sin poseer el objeto y valida con
  `Brakeza::isValidObjectPointer` antes de devolverlo.
- RNG de sesión con semilla compartida (`Net.random`), no `math.random`: imprescindible para lockstep y
  rollback.

### API agnóstica al modelo de sincronización (L3/L4)

```cpp
class INetSimulation {                      // lo implementa el juego (o un adaptador Lua)
    virtual void simulate(NetTick tick, const NetCommandSet &cmds) = 0;
    virtual void writeCommand(NetWriter &w, const LocalInput &in) = 0;   // opcional según modelo
    // Capacidades opcionales: el modelo comprueba qué ofrece el juego
    virtual bool saveState(NetWriter &w)  { return false; }   // rollback, resincronización
    virtual bool loadState(NetReader &r)  { return false; }
    virtual uint64_t checksum()           { return 0; }       // detección de desincronización
};

class ISyncModel {                          // Lockstep, ServerAuth, Rollback
    virtual void onLocalCommand(...) = 0;
    virtual void onRemotePayload(...) = 0;
    virtual void advance(NetTick tick) = 0; // decide qué ticks simular, con qué comandos
};
```

Cada modelo pide capacidades: lockstep necesita determinismo y checksum; rollback necesita
`saveState/loadState`; servidor autoritativo necesita snapshots y predicción opcional. Si el juego no
ofrece una capacidad, el modelo lo dice al configurar la sesión, no a mitad de partida.

## Ficheros

```
include/Net/NetTypes.h            tipos base (NetTick, PeerId, NetId, canales)
include/Net/ITransport.h          L0
include/Net/EnetTransport.h       L0 (ENet aislado en su .cpp: winsock2 no se filtra al resto)
include/Net/LoopbackTransport.h   L0 en memoria, para pruebas
include/Net/NetConditioner.h      L0 decorador de latencia/jitter/pérdida
include/Net/NetSession.h          L1
include/Net/NetClock.h            L1
include/Net/NetWriter.h           escritor/lector de bits
include/Net/NetEntityRegistry.h   L2
include/Net/NetRandom.h           RNG de sesión
include/Net/ISyncModel.h          L3 (interfaz)
include/Net/INetSimulation.h      L4 (interfaz)
include/Net/schemas/net_protocol.fbs
include/Net/generated/net_protocol_generated.h   (commiteado; target opcional net_protocol_flatc)
include/Components/ComponentNetwork.h
src/Net/*.cpp, src/Components/ComponentNetwork.cpp, src/LUA/BrakezaLuaBridge_Net.cpp
src/GUI/Windows/NetworkGUI.cpp    panel "Network"
third_party/enet, third_party/flatbuffers
```

## Fases

### Fase 0 — motor, sin red (hecha)
- `ComponentNetwork` registrado entre Sound y Render. Sin sesión ni paso fijo no hace nada: coste cero y
  comportamiento actual intacto.
- `preUpdate`: `transport->poll()`; `onUpdate`: ticks pendientes; `postUpdate`: `transport->flush()`.
- Paso fijo opcional, `onNetTick`, `NetId` + `NetEntityRegistry`, `Net.random`.

### Fase 1 — transporte y sesión (hecha)
- `EnetTransport` con los 5 canales; `LoopbackTransport`; `NetConditioner`.
- `NetSession`: `Hello{protocol, game_id, game_version, name}` / `Welcome{peer, tick_rate, model, seed,
  start_tick}`, `Envelope` con unión de mensajes, verificación de todo lo que entra, ping, reloj de red,
  lista de peers, chat.
- Lua: `Net.configure{...}`, `Net.host(port)`, `Net.join(host, port)`, `Net.leave()`,
  `Net.onPeerJoined/onPeerLeft/onConnected/onDisconnected/onChat`, `Net.localPeer()`, `Net.ping(peer)`,
  `Net.stats()`, `Net.tick()`, `Net.chat(text)`, `Net.random(...)`, `Net.register/object/idOf`.
- Panel ImGui "Network" (estado, peers, ping, pérdida, kB/s por canal, tick, controles del
  NetConditioner). CLI `--net-lag`, `--net-loss`, `--net-jitter`.
- Proyecto de prueba `assets/projects/Examples/Network/NetTestProject.json` (host/join por `--set`).

### Fase 2 — replicación genérica
- Colas de comandos por tick (`NetCommandSet`), con redundancia de los últimos N comandos en el canal 1.
- `Net.sendCommand(data)` desde Lua (tabla serializada con `NetWriter`, sin esquema por juego).
- Snapshots: el juego registra campos por entidad (posición, rotación, variables de script) y la capa
  los cuantiza y envía en delta contra el último snapshot confirmado.
- Creación/destrucción de entidades replicadas con `NetId` asignado por el servidor.

### Fase 3 — lockstep determinista (hecha)
- `LockstepModel`: retardo de entrada configurable, espera de comandos de todos los peers, checksum cada
  N ticks y aviso de desincronización con volcado del estado de ambos lados.
- Comandos con esquema por juego (`Net.defineCommand`) en lugar de tablas sueltas: el comando ocupa lo
  que ocupan sus campos y todas las máquinas lo decodifican igual. Grabación y reproducción de replays
  (adelantado de la fase 6).
- Auditoría de determinismo: `Net.random`, orden de iteración de objetos, físicas fuera de la
  simulación de red (Bullet no es determinista entre máquinas sin cuidado).
- Candidato natural: RTS (muchas unidades, pocas órdenes).

### Fase 4 — servidor autoritativo (hecha, sin headless)
- `ServerAuthModel`: el servidor simula, el cliente envía comandos y recibe snapshots; interpolación
  de entidades remotas, predicción local y reconciliación, relevancia por distancia.
- Pendiente: modo headless (sin ventana ni GL) para servidor dedicado.

### Fase 5 — rollback (hecha)
- `RollbackModel`: predicción de entradas remotas, `saveState/loadState` por tick, re-simulación al
  llegar la entrada real. Para juegos de pocos actores y acción rápida (lucha, deportes).
- Pendiente: sincronía de tiempo entre máquinas (el que arranca antes va por delante y se come todos los
  rollbacks; GGPO frena un poco al adelantado).

### Fase 6 — herramientas
- Grabación y reproducción de sesiones (comandos por tick), estadísticas en el Profiler, pruebas
  automáticas con `LoopbackTransport` y `NetConditioner`, lobby simple.

## Decisiones tomadas en las fases 0 y 1

- **Orden de componentes**: `ComponentNetwork` va entre Sound y Render (`COMPONENT_NETWORK = 6`,
  `COMPONENT_RENDER` pasa a 7). Los ticks corren después del `onUpdate` de los scripts globales y antes
  del de los objetos y del render.
- **Callbacks Lua fuera del componente**: viven en `BrakezaLuaBridge_Net.cpp`; el componente solo guarda
  `std::function`. Los tipos de sol dentro de clases cambian de tamaño entre unidades de compilación.
- **Parar los scripts cierra la sesión** (F1 o un error de Lua): se olvidan los callbacks, el registro de
  `NetId` y el paso fijo.
- **`onNetTick(tick, commands)`**: `commands` es una tabla vacía hasta la fase 2.
- **NetConditioner**: `lag` es latencia añadida al RTT (la mitad al enviar y la mitad al recibir), así
  que `--net-lag 150` en una sola instancia sube el ping unos 150 ms. La pérdida descarta en canales no
  fiables; en los fiables el paquete llega con el retraso de un reenvío y retiene a los de detrás. Como
  trabaja por encima de ENet, la pérdida que mide ENet sigue en 0: la simulada está en `dropped/resent`.
- **Ping de la sesión**: mide de frame a frame (el otro lado contesta en su siguiente `poll`), así que
  en localhost a 60 fps sale unos 15-20 ms. El cliente solo conoce su ping al host.
- **Chat**: el propio mensaje también llega al `onChat` local; el host reenvía a los demás con el
  remitente de la conexión, no el que diga el mensaje.
- **Namespace del protocolo**: `NetProto` (un namespace `Brakeza` chocaría con la clase `Brakeza`).
- **flatc no se vendoriza**: el `_generated.h` va commiteado y el target `net_protocol_flatc` solo
  aparece si CMake encuentra un `flatc` 25.12.19.

## Decisiones tomadas en la fase de lockstep

- **Estrella con el host de relé**: cada peer manda al host un bundle por tick (el comando vacío
  explícito es un bundle con 0 comandos); el host junta los de todos los participantes y reparte el
  conjunto confirmado (`MsgTickSet`). Nadie simula un tick sin su conjunto: si falta, se espera
  (`stalls`) y el tiempo pendiente se guarda para ponerse al día.
- **Input delay**: lo ordenado al simular el tick T se ejecuta en T + delay. Los primeros `delay` ticks
  son vacíos por definición. En localhost basta 4; con `--net-lag 150` hace falta 8 para no esperar.
- **Arranque**: solo el host llama a `Net.startLockstep`; manda `MsgStart` (tick inicial, delay,
  intervalo de checksum, participantes) y cierra la sesión a nuevas uniones ("game in progress"). El
  RNG de sesión se resiembra con `seed ^ tickInicial` en todas las máquinas. `Net.onLockstepStart`
  es el sitio para reiniciar la partida.
- **Checksums**: cada `checksumInterval` ticks el juego devuelve su estado en `onNetChecksum` (número o
  cadena, se pasa por FNV-1a de 64 bits); los clientes lo mandan al host. Si no coincide, el host avisa a
  todos, cada uno se para (`Net.onDesync`) y escribe `logs/net/net_desync_t<tick>_peer<p>.txt` con lo
  que devuelve `onNetDump`; los clientes además mandan su volcado al host.
- **Un peer que se va** deja de contar para los ticks aún no confirmados: la partida sigue con el resto.
- **Replays**: `Net.record()` antes de arrancar guarda semilla, peers, tick inicial y los conjuntos de
  comandos de los ticks que tuvieron alguno, más los checksums. `Net.playReplay(nombre, velocidad)`
  los simula de nuevo (sin red) y compara los checksums (`Net.onReplayEnd(checked, mismatches)`).
- **`onNetTick(tick, commands)`**: `commands = {{peer, name, campos...}}` ordenados por peer, igual en
  todas las máquinas. Sin modelo de sincronización, `Net.send` entrega en el tick siguiente (útil para
  probar la lógica en solitario).

- **Inputs no fiables** (corregido tras la primera versión): con los bundles por el canal fiable, cada
  paquete perdido retenía a los siguientes unos 300 ms y con `--net-lag 150 --net-loss 5` la partida iba
  al 79 %. Ahora bundles y conjuntos confirmados van por el canal `Inputs` (no fiable, secuenciado)
  repitiendo lo que el otro lado aún no ha confirmado, y se repiten cada ~30 ms aunque nadie simule.

## Decisiones tomadas en la fase de servidor autoritativo

- **Canal nuevo `Inputs`** (no fiable, secuenciado). `kProtocolVersion` pasa a 2.
- **Entidades con esquema**: `Net.defineEntity(nombre, campos, {x=, y=, z=})`. Los campos son los
  mismos tipos que los comandos (sin `str`); cada valor viaja como entero de cable (cuantizado) y el
  delta compara enteros. El servidor crea con `Net.spawn(tipo, dueño, tabla)` y el motor lee la tabla
  antes de cada snapshot: el juego solo modifica su tabla.
- **Snapshots delta**: contra el último snapshot que el cliente confirmó (lo confirma en cada paquete de
  inputs). Van solo las entidades nuevas o con algún campo cambiado (un bit por campo) y la lista de
  las que salen. Sin baseline, completo. 80 cubos + 2 jugadores con relevancia 30 m: ~145 B por
  snapshot a 15 Hz, ~25-30 kbps.
- **Inputs**: el cliente repite en cada paquete todos los inputs sin confirmar (hasta 32). El servidor
  consume uno por tick y cliente; si la cola pasa de `maxInputQueue` aplica varios en el mismo tick en
  lugar de descartarlos (descartar dejaba al cliente con movimientos predichos que el servidor nunca
  hizo: correcciones de varios metros).
- **Reconciliación en Lua**: `Net.onReconcile(id, estado, inputs)` da el estado autoritativo y los
  inputs pendientes ya decodificados; el juego reaplica su propia función de movimiento.
- **Interpolación**: el cliente estima el tick del servidor con su reloj y los snapshots, y pinta
  `interpolation` ms por detrás, entre las dos muestras que lo rodean (sin extrapolar).
- **Relevancia**: lo propio siempre; el resto si está a menos de `relevance` de tu primera entidad.

## Decisiones tomadas en la fase de rollback

- **Estado por tick desde Lua**: `INetSimulation` pasa a `saveState(tick)`, `loadState(tick)` y
  `forgetStatesBefore(tick)`. El puente guarda lo que devuelve `onNetSave(tick)` de cada script global en
  un mapa por tick y se lo da a `onNetLoad(tick, estado)`. El juego decide qué copia.
- **Predicción**: el input remoto que falta es el último real sin huecos de ese peer. Por eso los inputs
  deben ser estado ("qué dirección está pulsada") y mandarse cada tick.
- **Red**: estrella con el host de relé, en el canal `Inputs`. Cada paquete lleva, en orden y desde lo
  primero que le falta al otro lado, hasta 32 ticks por peer, y lo que confirma de cada peer. Mandar "lo
  último" en vez de "lo primero que falta" dejaba huecos que no se cerraban nunca.
- **Rollback**: al llegar un input distinto del predicho para un tick ya simulado se apunta el tick más
  antiguo; en el siguiente tick se carga su estado y se re-simula hasta el presente (`Net.isResimulating()`
  es `true` mientras tanto). Se espera (stall) si se va más de `maxRollback` ticks por delante de lo
  confirmado.
- **Checksums**: solo de ticks confirmados (todos los inputs hasta ahí reales); el host compara y, si no
  coinciden, todos escriben su volcado (`net_rollback_desync_*`).
- **Fallo encontrado en la prueba**: el recorte de inputs viejos borraba ticks aún sin simular cuando el otro
  peer iba por delante (se predecía con el input de un tick posterior: desync al primer checksum). Ahora se
  guarda todo desde el siguiente tick a simular y lo que algún peer aún no tiene.

## API Lua unificada

- **Una sola entrada**: `Net.start("lockstep" | "server" | "rollback", opciones)` (solo el host; los
  clientes lo siguen) y `Net.onSyncStart(fn(tick, peers, modelo))` en todas las máquinas, también al
  reproducir un replay. Sustituye a `startLockstep`, `startServerAuth` y `onLockstepStart`.
- **Capacidades**: `Net.start` comprueba lo que pide cada modelo y da un error claro si falta:
  `onNetTick` siempre; `Net.defineEntity` para `server`; `onNetSave` y `onNetLoad` para `rollback`
  (aviso si lockstep no tiene `onNetChecksum`).
- **Autoridad**: `Net.isAuthority()` (todos en lockstep/rollback, solo el servidor en `server`),
  `Net.isMine(id)`, `Net.model()`, `Net.participants()`, `Net.isResimulating()`.
- **`Net.bind(id, objeto)`**: el motor coloca el objeto en la posición de la entidad cada frame
  (interpolada en los clientes). La demo de servidor autoritativo ya no mueve las vistas a mano.
- **Estadísticas en un sitio**: `Net.stats().sync` sustituye a `Net.syncStatus()`.
- **Fallo de sesión encontrado**: ENet ordena por canal y no entre canales; con pérdidas el arranque del
  modelo (canal Commands) podía llegar al cliente antes que el Welcome (Control) y se tiraba. Ahora el
  cliente guarda lo que llega antes del Welcome y lo procesa después.
- Documentación de usuario: `website/docs/6-multiplayer/`.

## Cómo probar

```
Brakeza3D -p Examples/Network/NetTestProject.json --log-console --set netRole=host --set netSeconds=16
Brakeza3D -p Examples/Network/NetTestProject.json --log-console --set netRole=join --set netSeconds=10 --net-lag 150 --net-loss 5
```

Cada instancia termina con una línea `[NetTest] RESULT PASS|FAIL ...` (ping, chat recibido, ticks,
paquetes descartados/reenviados por el acondicionador).

Lockstep con 200 cubos (bots en los dos lados), replay y desync forzado:

```
Brakeza3D -p Examples/Network/LockstepCubesProject.json --log-console --set netRole=host --set netSeconds=200 [--set inputDelay=8]
Brakeza3D -p Examples/Network/LockstepCubesProject.json --log-console --set netRole=join --set netSeconds=185 [--net-lag 150 --net-loss 5]
Brakeza3D -p Examples/Network/LockstepCubesProject.json --log-console --set netRole=replay --set replaySpeed=8
Brakeza3D -p Examples/Network/LockstepCubesProject.json --log-console --set netRole=join --set desyncAt=100     (el cliente hace trampa)
```

Servidor autoritativo (bot en las dos instancias; sin `netBot`, WASD):

```
Brakeza3D -p Examples/Network/ServerAuthProject.json --log-console --set netRole=host --set netBot=true --set netSeconds=70
Brakeza3D -p Examples/Network/ServerAuthProject.json --log-console --set netRole=join --set netBot=true --set netSeconds=60 [--net-lag 150 --net-loss 5]
```

Rollback (dos bolas que se empujan; bot en las dos instancias, sin `netBot` WASD):

```
Brakeza3D -p Examples/Network/RollbackProject.json --log-console --set netRole=host --set netBot=true --set netSeconds=50
Brakeza3D -p Examples/Network/RollbackProject.json --log-console --set netRole=join --set netBot=true --set netSeconds=42 [--net-lag 150 --net-loss 5]
```

El input delay lo decide el host. El host graba `logs/net/lockstep_cubes.bzr` al terminar; el replay acaba con `checked=N mismatches=0`
y el mismo `hash` final que el host.

Fallo anterior a esta rama, visto al escribir la prueba: `print()` de Lua pasa el texto a
`Logging::Message` como formato de printf, así que un `%` en lo impreso puede tumbar el motor
(`"%n"`). `NetChatTest.lua` lo esquiva; el arreglo de fondo es registrar `print` con `"%s"`.

## Riesgos

- **Determinismo** (lockstep/rollback): coma flotante entre compiladores, Bullet, orden de `objects`.
  Por eso lockstep va después de tener la capa genérica y con checksum desde el primer día.
- **Scripts Lua**: `onUpdate` mezcla simulación y presentación. `onNetTick` separa la simulación; el
  juego tiene que mover su lógica ahí para jugar en red.
- **Plugins C++**: añadir el componente desplaza `COMPONENT_RENDER` de 6 a 7; los plugins compilados
  contra las cabeceras antiguas deben recompilarse.
