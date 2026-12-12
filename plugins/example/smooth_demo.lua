--[[
 Ejemplo de uso del mecanismo de plugins C++ (plugins/example/Smooth.cpp).
 Tipo: script de objeto (adjuntalo a cualquier Object3D).

 Antes: powershell plugins/build_plugin.ps1 plugins/example/Smooth.cpp   (genera plugins/bin/Smooth.dll)
 El motor la carga al arrancar; Noise y Spring aparecen como tipos de Lua, igual que Vertex3D o Color.
--]]

local noise, spring, t, center

function onStart()
    if Noise == nil or Spring == nil then
        print("Plugin Smooth no cargado: compilalo con plugins/build_plugin.ps1 y reinicia el motor")
        return
    end

    center = this:getPosition()
    noise  = Noise.new(7)               -- semilla 7: mismo recorrido en cada ejecucion
    spring = Spring.new(40, 8)          -- rigidez 40, amortiguacion 8
    spring:reset(center)
    t = 0
    print("Smooth demo: " .. this:getName())
end

function onUpdate()
    if noise == nil then return end

    local dt = Brakeza:getDeltaTime()
    t = t + dt

    -- Objetivo errante: ruido continuo en cada eje (desfasado para que no vayan en diagonal)
    local target = Vertex3D.new(
        center.x + noise:get1D(t * 0.6) * 4,
        center.y + noise:get1D(t * 0.6 + 100) * 2,
        center.z + noise:get2D(t * 0.4, 5) * 4
    )

    -- El objeto sigue al objetivo con inercia (muelle amortiguado): movimiento organico
    this:setPosition(spring:step(target, dt))
end
