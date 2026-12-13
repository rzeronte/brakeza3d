# Informe: sistema de scripting de objetos y escenas

Fecha: 2026-10-09

## Resumen ejecutivo

El sistema tiene una base sólida: escenas y scripts serializables, parámetros editables, entornos aislados para scripts globales, carga asíncrona con callbacks en el hilo principal, eliminación diferida de escenas y objetos, y profiling por script.

Los principales riesgos no están en la capacidad general, sino en el contrato de ejecución: los scripts de objeto no están aislados entre sí, el hot reload global no recarga el código efectivamente y el ciclo de vida `onStart` / `onEnd` no es consistente entre detener, descargar, reiniciar o cargar una escena aditiva.

## Hallazgos prioritarios

### 1. Crítico — los scripts de un mismo objeto comparten entorno Lua

`Object3D` crea un único `luaEnvironment` para el objeto, inyecta `this` y carga todos los scripts adjuntos dentro de ese entorno. Después, para cada script, busca `onUpdate` en *ese mismo entorno*.

Consecuencia: si un objeto tiene los scripts A y B, el último que se cargue sobrescribe `onStart`, `onUpdate`, `postUpdate` y toda variable global no declarada `local` del anterior. El bucle puede ejecutar varias veces el callback del último script en vez de ejecutar A y B.

Referencias:

- `src/3D/Object3D.cpp`: `ReloadScriptsEnvironment()` (entorno único y carga de todos los scripts).
- `src/3D/Object3D.cpp`: `RunScripts()` y `postUpdate()` (consulta `environment[func]` por cada script).

Recomendación: cada instancia de `ScriptLUA` de objeto debe tener su propio `sol::environment`, heredando de los globals de Lua e inyectando la misma referencia `this`. El parámetro editable también debería aplicarse a ese entorno propio.

### 2. Crítico — recarga global incompleta

`ComponentScripting::ReloadLUAScripts()` actualiza el texto de los scripts globales con `ReloadScriptCode()`, pero no marca `globalLoaded = false`, no limpia `globalFuncCache` y no vuelve a ejecutar el chunk Lua.

`ScriptLUA::RunGlobal()` solo evalúa el contenido cuando `globalLoaded` es falso; por tanto, la recarga masiva puede seguir ejecutando funciones cacheadas del código anterior.

Referencias:

- `src/Components/ComponentScripting.cpp`: `ReloadLUAScripts()`.
- `src/Misc/ScriptLUA.cpp`: `RunGlobal()` y `setGlobalLoaded()`.

Recomendación: usar para cada global el mismo protocolo que ya emplea `ReloadScriptEnvironment(name)`: ejecutar `onEnd` del código actual, invalidar entorno y caché, cargar el nuevo chunk, reaplicar tipos/parámetros y ejecutar `onStart`.

### 3. Alto — ciclo de vida inconsistente

`onEnd` no se ejecuta de forma general al detener Lua, descargar una escena o eliminar scripts. En cambio, `RunProjectScriptsOnStart()` vuelve a invocar `onStart` en todos los scripts de proyecto sin exigir un `onEnd` anterior.

Esto funciona si todos los `onStart` son idempotentes y realizan su propia limpieza, pero convierte una regla que debería dar el motor en una obligación implícita de cada sistema. Es especialmente frágil para eventos, objetos temporales, cachés, luces, audio, jobs y referencias a objetos.

Referencias:

- `src/Components/ComponentScripting.cpp`: `StopLUAScripts()`, `RunProjectScriptsOnStart()` y métodos de borrado.
- `src/Loaders/SceneLoader.cpp`: `UnloadScene()`.

Recomendación: documentar y hacer cumplir el contrato:

1. `onStart`: exactamente una vez por activación de instancia.
2. `onEnd`: exactamente una vez antes de descarga, reemplazo o parada.
3. `reload`: `onEnd` antiguo -> entorno limpio -> código nuevo -> parámetros -> `onStart`.
4. `restart`: operación explícita, no equivalente implícito a repetir `onStart`.

### 4. Alto — scripts de escena añadidos durante la ejecución no reciben `onStart`

`AddSceneLUAScript()` incorpora el script, reconstruye el índice y carga variables, pero no llama a `onStart` si Lua ya está en ejecución. Una escena aditiva cargada después de `PlayLUAScripts()` puede comenzar a recibir `onUpdate` sin inicialización.

Referencia: `src/Components/ComponentScripting.cpp`, `AddSceneLUAScript()`.

Recomendación: al añadir un script en estado `LUA_PLAY`, inicializar su entorno y ejecutar `onStart` de forma diferida y ordenada, antes de que pueda recibir su primer `onUpdate`.

### 5. Alto — `ticks_per_second` no representa un tick de ciclo completo

`ShouldTick()` se evalúa cada vez que se invoca una función distinta. Por ello `onUpdate` y `postUpdate` compiten por el mismo acumulador y pueden ejecutarse en frames diferentes. Además, toda función salvo `onStart`, incluido `onEnd`, queda sometida al throttle.

Referencia: `src/Misc/ScriptLUA.cpp`, `ShouldTick()` y `RunEnvironment()`.

Recomendación: decidir una sola vez por frame si el script hace tick; conservar ese resultado para sus fases. `onStart`, `onEnd`, recarga y callbacks de eventos nunca deberían estar limitados por `ticks_per_second`. Si se necesita una frecuencia fija, pasar también un `dt` acumulado al tick.

### 6. Alto — `AttachScriptAsync` conserva un puntero crudo

`ThreadJobReadObjectScript` retiene `Object3D*` mientras lee archivos en segundo plano. Si el objeto se marca y libera antes del callback, `AttachAndInitScript()` y el log final pueden usar memoria inválida.

Referencia: `include/Threads/ThreadJobReadObjectScript.h`.

Recomendación: almacenar el id único del objeto y resolverlo en el callback; alternativamente, usar una referencia/handle con validación por `Brakeza::isValidObjectPointer`. El job debe liberar el script cargado si el objeto ya no existe.

## Rendimiento

### Ejecución de scripts de objeto

Los scripts de objeto se ejecutan para todos los objetos activos antes del culling de frustum. Es correcto para simulación, pero el coste crece linealmente con `objetos activos x scripts por objeto`, incluso si el objeto está fuera de cámara.

Referencia: `src/Components/ComponentRender.cpp`, `onUpdateSceneObjects()`.

Para objetos con lógica puramente visual, convendría tener una política explícita: simulación siempre, actualización distante a menor frecuencia, o suspensión cuando el objeto está fuera de interés.

### Trabajo evitable por frame

En `Object3D::RunScripts()` y `Object3D::postUpdate()` se construyen strings de profiling y se hace lookup de callbacks en el entorno por cada script y frame, incluso si el profiling detallado está apagado. Los scripts globales sí cachean callbacks; los de objeto no.

Recomendación:

- crear claves de profiling solo si el profiling está activo;
- cachear `onUpdate`, `postUpdate`, `onStart`, `onEnd` por script/entorno;
- invalidar esas cachés al recargar;
- medir antes de optimizar el coste de `sol` frente al contenido de cada script.

### Comunicación por strings

`getGlobalScriptVar("Sistema", "campo")` y `setGlobalScriptVar(...)` son útiles y rápidos para prototipado, HUD y configuración, pero esconden dependencias: no hay tipo, declaración, renombrado seguro, ownership ni notificación de cambios. En sistemas de juego grandes se multiplican las consultas por frame.

Recomendación: mantener este mecanismo para configuración/UI, pero crear APIs de sistema o snapshots de estado para los datos críticos y de alta frecuencia. Los eventos de un solo disparo deberían expresarse como colas/eventos, no como campos globales sondeados continuamente.

## Orden de frame observado

La secuencia efectiva es aproximadamente:

```text
Globales y scripts de escena: onUpdate
Objetos: onUpdate
Render/simulación visible
Globales y scripts de escena: postUpdate
Objetos: postUpdate
```

Por tanto `postUpdate` global/de escena no ocurre después de *todos* los `postUpdate` de objeto. El comportamiento puede ser válido, pero debe documentarse porque el nombre sugiere una barrera global final que hoy no existe.

## Aspectos positivos

- Los scripts globales sí reciben un entorno por script y cachean sus funciones.
- Las llamadas Lua se protegen con `sol::protected_function`, evitando que una excepción C++ propague sin control.
- El perfil detallado por scripts es una buena herramienta de diagnóstico.
- La carga de escena protege la vida de `Scene` mientras hay jobs asíncronos u objetos diferidos; es una solución prudente a UAFs.
- La incorporación de scripts dinámicos de objeto se difiere fuera de una iteración Lua activa.

## Plan recomendado

1. Corregir el aislamiento de entornos de scripts de objeto.
2. Arreglar la recarga completa de scripts globales y definir un único protocolo de recarga.
3. Formalizar el ciclo de vida y garantizar `onEnd` en stop/unload/reload.
4. Arreglar la semántica de `ticks_per_second`.
5. Proteger `AttachScriptAsync` con handles validables.
6. Cachear callbacks de objeto y evitar asignaciones de profiler cuando esté desactivado.
7. Introducir contratos explícitos de comunicación en los sistemas más acoplados.

