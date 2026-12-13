# Informe de mejoras de arquitectura — Brakeza3D

Fecha: 2026-10-03  
Alcance: arquitectura del motor C++17; no cubre la lógica específica del proyecto RTS.

## Resumen ejecutivo

Brakeza3D ya dispone de capacidades valiosas: un bucle de frame explícito, render diferido y por colas, carga asíncrona, integración con Bullet y Lua, y herramientas de editor. El principal límite para evolucionarlo no es la falta de subsistemas, sino el **acoplamiento entre ellos**: el núcleo, objetos, escenas, render, GUI y cargadores se conocen directamente y muchos dependen de singletons globales.

La recomendación es una modernización gradual en cuatro frentes:

1. hacer explícita la propiedad y vida de objetos/recursos;
2. sustituir el acceso global por un contexto de servicios inyectado en los límites;
3. separar datos de escena, ejecución en runtime y presentación/render;
4. encapsular las operaciones asíncronas como tareas con cancelación y resultados seguros.

No se recomienda adoptar ECS, un *render graph* completo o módulos de C++ como primer paso: aportarían riesgo elevado antes de resolver las fronteras y contratos actuales.

## Fotografía de la arquitectura actual

```text
Brakeza (bucle y registro)
  ├─ Components (singleton y contenedor indexado)
  │   ├─ Render ── OpenGL, selección, UI, carga de escena/proyecto
  │   ├─ Collisions ── Bullet
  │   ├─ Scripting ── Lua y Scene
  │   └─ Window, Input, Camera, Sound
  ├─ objetos Object3D* y sus índices
  ├─ ThreadPool de cómputo e imágenes
  └─ GUI

Scene ── Object3D*; Object3D hereda Collider y además contiene transform,
scripts Lua, relación padre/hijos, estado de render y referencias a Scene.
```

Evidencia principal en el código:

- `Brakeza` centraliza bucle, pools, GUI, registro e índices de objetos en `include/Brakeza.h` y `src/Brakeza.cpp`.
- `Components` es un singleton con `std::vector<Component*>`, y sus accesores dependen de posiciones fijas del vector (`include/Components/Components.h`).
- `ComponentRender` incluye cargadores, UI, selección, shaders y OpenGL en una sola interfaz (`include/Components/ComponentRender.h`).
- `Scene` y `Object3D` mantienen relaciones bidireccionales mediante punteros crudos (`include/Loaders/Scene.h`, `include/3D/Object3D.h`).
- La carga usa `ThreadPool`, callbacks al hilo principal y numerosos `ThreadJob*` que capturan punteros del dominio (`include/Render/ThreadPool.h`, `include/Threads/`).

## Hallazgos priorizados

| Prioridad | Hallazgo | Impacto | Mejora propuesta |
|---|---|---|---|
| P0 | Propiedad manual de objetos, escenas, scripts y shaders mediante punteros crudos. | *Use-after-free*, dobles borrados y reglas de destrucción difíciles de demostrar, especialmente con callbacks asíncronos. | Definir dueños únicos con `std::unique_ptr`; publicar referencias no propietarias como `T*`, `std::weak_ptr` o identificadores estables. |
| P0 | `Components::get()` y `Brakeza::get()` son dependencias globales muy extendidas. | Las pruebas aisladas y el uso de más de una instancia son muy difíciles; cualquier subsistema puede alcanzar cualquier otro. | Introducir `EngineServices`/`RuntimeContext` e inyectarlo en los puntos de composición; conservar adaptadores globales solo durante la migración. |
| P0 | `Object3D` combina entidad, transform, física, scripts, jerarquía, selección y estado de render. | Cambios locales producen recompilaciones, acoplamiento y efectos secundarios entre sistemas. | Extraer primero `Transform`, `ScriptComponent`, `RenderState` y `PhysicsBody`; mantener `Object3D` como fachada compatible temporal. |
| P1 | `ComponentRender` concentra render, assets visuales, UI, selección y carga de proyecto/escena. | Alto tamaño y dependencia de cabeceras; cambia por motivos no relacionados y dificulta probar render. | Separar `Renderer`, `RenderResourceCache`, `SelectionService`, `UIRenderer` y `SceneLoadCoordinator`. |
| P1 | La API de componentes depende de un orden implícito y usa *casts* C-style. | Un cambio en el registro puede causar comportamiento indefinido y no queda expresado en tipos. | Registrar por tipo o claves tipadas; usar `std::unique_ptr<Component>` y `dynamic_cast` solo como medida transitoria, preferiblemente sin necesidad de *cast*. |
| P1 | La concurrencia protege casos concretos, pero la validez se controla con punteros y contadores manuales. | Los contratos de hilo y cancelación no son uniformes; recargar escenas es delicado. | Tareas con `CancellationToken`, `LoadRequestId`/época, resultados inmutables y aplicación exclusiva en hilo principal. |
| P2 | El build agrupa prácticamente todo en un único ejecutable y el código fuente mezcla dominio, plataforma y terceros. | Compilaciones y validación lentas; límites arquitectónicos no se pueden hacer cumplir. | Dividir CMake en librerías `engine-core`, `engine-runtime`, `engine-render`, `engine-editor` y `engine-platform`; excluir terceros de los globos de análisis. |
| P2 | No hay una capa visible de contratos de eventos/datos entre sistemas. | Lua, física, GUI y render se llaman de forma directa y el orden de frame es frágil. | Crear eventos de dominio de alcance corto y comandos encolados (`Spawn`, `Destroy`, `LoadScene`, `SetActive`). |

## Riesgos concretos observados

### 1. Ciclo de vida distribuido

La propia documentación de `Brakeza`, `Scene` y varios `ThreadJob` contiene protecciones específicas para evitar punteros colgantes durante borrado diferido, carga y descarga. Son correcciones necesarias, pero señalan que el ciclo de vida no está modelado en la API. Por ejemplo, `Scene` lleva un contador manual de trabajos pendientes y debe esperar también a que su vector de objetos esté vacío antes de destruirse.

La regla objetivo debe ser sencilla:

```text
World/SceneRuntime posee entidades y componentes
AssetManager posee recursos compartidos
TaskScheduler posee tareas
Los demás sistemas solo reciben handles o vistas no propietarias
```

La destrucción se solicita mediante comando y se materializa en una barrera conocida del frame; nunca desde un callback arbitrario.

### 2. Dependencias globales

Se localizaron 118 ficheros de producción que invocan `Components::get()` y 81 que invocan `Brakeza::get()` (excluyendo terceros y ejemplos). Esta métrica no es un defecto funcional por sí misma, pero cuantifica el radio de cambio de ambos singletons.

El primer objetivo no es eliminar todo acceso global de golpe, sino impedir que aumente:

- Los constructores de servicios nuevos reciben interfaces mínimas (`IRenderer`, `IObjectRegistry`, `ITaskScheduler`).
- `Brakeza::Start()` construye y conecta esos servicios.
- Las clases heredadas se migran por verticales: carga de escena, después render, después editor.
- El singleton queda como adaptador marcado como obsoleto hasta que no tenga consumidores internos.

### 3. Modelo de objeto demasiado ancho

`Object3D` hereda de `Collider` y conserva tanto la transformación como scripts, referencias a escenas, relaciones padre/hijo y opciones de render. Esta jerarquía fuerza a que un objeto sin física cargue la dependencia conceptual de colisión, e impide tener varias representaciones de física o render para una misma entidad.

La evolución prudente es composición, no una migración ECS masiva:

```text
EntityId
 ├─ TransformComponent
 ├─ RenderableComponent     (opcional)
 ├─ PhysicsBodyComponent    (opcional)
 ├─ ScriptComponent         (opcional)
 └─ HierarchyComponent      (opcional)
```

`Object3D` puede exponer la API Lua existente y delegar internamente mientras se migran serializadores y editor. Solo se debe valorar un ECS de almacenamiento denso después de disponer de estos componentes y de perfiles que demuestren que el acceso por datos es el cuello de botella.

### 4. Render y presentación mezclados

`ComponentRender` conoce shaders OpenGL, framebuffer, objetos, caché de imágenes, selección, UI y cargadores. La separación recomendada preserva el pipeline actual (incluidos G-Buffer, sombras, colas y postprocesado), pero cambia las responsabilidades:

| Servicio | Responsabilidad |
|---|---|
| `RenderExtractor` | Lee una vista inmutable del mundo y genera `RenderFrame`. |
| `Renderer` | Ejecuta pases OpenGL a partir de `RenderFrame`; no conoce Lua ni cargadores. |
| `RenderResourceCache` | Posee texturas, mallas, programas y su liberación en el contexto GL. |
| `SelectionService` | Traduce resultados de picking a `EntityId`/submalla. |
| `UIRenderer` | Dibuja UI sobre la salida final y no modifica el mundo directamente. |

Esto también permite pruebas de `RenderExtractor` sin contexto OpenGL, y hará viable sustituir o ampliar el backend gráfico sin arrastrar la carga de escenas.

### 5. Carga asíncrona y cambios de mundo

El patrón actual de proceso en worker y callback en hilo principal es correcto. Debe consolidarse con un contrato único:

1. El worker solo parsea/decodifica y devuelve datos propios e inmutables (`LoadedSceneData`, `MeshData`, etc.).
2. El callback comprueba un `LoadRequestId` vigente y encola comandos de creación.
3. Una fase fija del hilo principal aplica los comandos y publica el estado nuevo.
4. Cancelar invalida el identificador; no requiere que el worker toque objetos del mundo.

Para recursos GPU, la subida a OpenGL sigue ocurriendo en el hilo con contexto GL. Conviene documentar explícitamente qué métodos son *main-thread only* y afirmarlo en modo de desarrollo.

## Arquitectura objetivo incremental

```text
                 ┌──────────────── EngineApp ────────────────┐
                 │ composición, bucle, configuración          │
                 └───────────────┬────────────────────────────┘
         ┌───────────────────────┼────────────────────────┐
         │                       │                        │
  RuntimeContext             TaskScheduler            Platform
  ├─ World                   └─ resultados propios     ├─ SDL window/input
  ├─ AssetManager                                      └─ audio/filesystem
  ├─ PhysicsSystem
  ├─ ScriptSystem                  RenderFrame
  └─ CommandBuffer                     │
         │                              ▼
         └──── vista de solo lectura → Renderer → OpenGL

Editor/UI ── comandos y consultas tipadas ── RuntimeContext
```

Principios que deben mantenerse:

- Un único hilo es dueño del mundo mutable y del contexto OpenGL.
- Las dependencias apuntan hacia abstracciones de núcleo, nunca desde núcleo hacia GUI/OpenGL/Lua.
- Los recursos tienen un dueño claro; las referencias de larga vida usan handles con generación.
- El orden del frame es un contrato nombrado y probado, no un efecto de la posición en un vector.
- La compatibilidad de JSON y API Lua se conserva mediante adaptadores hasta una versión mayor.

## Hoja de ruta propuesta

### Fase 0 — Línea base y guardrails (1–2 semanas)

- Crear `ARCHITECTURE.md` con las capas autorizadas y el orden de frame actual.
- Añadir CI de compilación y pruebas de humo para cargar, descargar y recargar una escena.
- Activar sanitizadores de direcciones/undefined behavior en un perfil compatible y ejecutar el escenario de carga.
- Añadir reglas de inclusión/lint que impidan nuevas llamadas a `Components::get()` fuera de adaptadores designados.
- Medir tiempo de build, carga, uso de memoria y número de callbacks atrasados para disponer de comparación.

Criterio de salida: el comportamiento actual queda protegido antes de cambiar propiedad o concurrencia.

### Fase 1 — Propiedad, handles y comandos (2–4 semanas)

- Convertir el contenedor de componentes a `std::vector<std::unique_ptr<Component>>`.
- Crear `EntityId` y `SceneId` con generación; exponer consultas seguras desde `ObjectRegistry`.
- Incorporar `WorldCommandBuffer` para altas, bajas y cambios de escena al cierre de una fase de frame.
- Convertir el resultado de la lectura de una escena a un DTO propio antes de tocar el mundo.
- Mantener `Object3D*` únicamente como vista efímera detrás de una consulta validada.

Criterio de salida: descargar/reiniciar una escena no requiere registros globales de punteros vivos ni contadores de vida repartidos para los nuevos flujos.

### Fase 2 — Contexto e interfaces (3–5 semanas)

- Introducir `RuntimeContext` y las interfaces mínimas para tareas, objetos, assets y render.
- Migrar primero `SceneLoader` y sus `ThreadJob` para que no llamen a `Brakeza::get()` ni `Components::get()`.
- Sustituir el registro indexado por un registro por tipo; eliminar los *casts* C-style de los accesores.
- Pasar `Config` como configuración inmutable de arranque y ajustes observables, en vez de dependencia global en cada `Component`.

Criterio de salida: un test puede instanciar un cargador de escena con dobles de `IObjectRegistry` e `ITaskScheduler`.

### Fase 3 — Fronteras de render y objeto (4–8 semanas)

- Extraer el `RenderExtractor` y `Renderer`; mover la carga fuera de `ComponentRender`.
- Separar `Object3D` por composición sin cambiar inicialmente el formato JSON ni la API Lua.
- Migrar selección y UI a comandos/consultas; el editor deja de mutar colecciones del mundo directamente.
- Aislar recursos OpenGL bajo RAII (`GLTexture`, `GLBuffer`, `GLProgram`) con destrucción en el hilo correcto.

Criterio de salida: un `RenderFrame` de una escena puede construirse y verificarse sin inicializar SDL/OpenGL.

### Fase 4 — Modularización y limpieza (2–4 semanas)

- Separar objetivos CMake por capa y dependencias externas.
- Eliminar los adaptadores singleton sin consumidores internos.
- Eliminar rutas de compatibilidad después de una ventana de deprecación publicada.
- Revisar si ECS o *render graph* resuelven un problema medido; no adoptarlos por moda.

## Decisiones técnicas recomendadas

| Decisión | Recomendación |
|---|---|
| Entidades runtime | `EntityId { index, generation }`; evita desreferenciar memoria liberada. |
| Propiedad | `unique_ptr` por defecto; `shared_ptr` solo para assets realmente compartidos; `weak_ptr` no como sustituto genérico de diseño. |
| Datos entre hilos | DTOs sin punteros al mundo, `std::future`/cola de resultados y token de cancelación. |
| Dependencias | Interfaces pequeñas inyectadas; construcción en `EngineApp`/composition root. |
| Eventos | Cola local al frame y tipos explícitos; evitar un bus global sin propietario ni orden. |
| Errores | `Expected<T, LoadError>` (o equivalente C++17) para carga; no usar `nullptr` como único canal de error. |
| Recursos GPU | RAII y cola de destrucción asociada al hilo/contexto GL. |
| Compatibilidad | Adaptadores para Lua y JSON; versionar escenas antes de cambios incompatibles. |

## Pruebas y métricas de aceptación

La refactorización debe avanzar con resultados comprobables:

- Prueba de ciclo de vida: cargar, ocultar, descargar, recargar y destruir una escena repetidamente con trabajos en vuelo.
- Prueba de determinismo: aplicar la misma secuencia de comandos produce el mismo conjunto de entidades y estados.
- Prueba de hilo: las tareas no acceden a `World` ni OpenGL fuera de la fase permitida.
- Prueba de compatibilidad: escenas JSON y scripts Lua existentes siguen funcionando durante cada fase.
- Prueba de render: snapshots o validación de `RenderFrame` para opacos, transparentes, luces, selección y postprocesado.
- Métricas: tiempo de compilación incremental, tiempo de carga, FPS/p95 de frame, memoria máxima y número de dependencias globales restantes.

Como objetivos de proceso, cada fase debe reducir el número de consumidores de singletons, no aumentar el uso de punteros propietarios crudos, y no empeorar el p95 de frame o la carga más de un umbral acordado (por ejemplo, 5 %) sin un beneficio explícitamente aceptado.

## Orden recomendado de ejecución

La primera entrega útil es **Fase 0 + el vertical de carga de escenas de Fase 1**. Ataca el riesgo más alto —vida de objetos junto con asincronía— y crea el patrón que luego podrán reutilizar física, render y editor. Extraer `ComponentRender` o sustituir `Object3D` antes de ello amplificaría la superficie de cambio sin haber estabilizado el modelo de propiedad.

