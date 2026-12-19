# Compila un plugin C++ (clase propia expuesta a Lua) a plugins/bin/<nombre>.dll.
#   powershell plugins/build_plugin.ps1 plugins/example/Counter.cpp [-BuildDir cmake-build-release-mingw-brakezabundle] [-Gxx C:/ruta/g++.exe]
# Usa el mismo compilador y flags que el motor (ABI identica) y enlaza contra libBrakeza3D.dll.a, generada al compilar el
# motor con BRAKEZA_PLUGINS=ON (por defecto). Hay que recompilar el plugin cada vez que se recompile el motor.
param(
    [Parameter(Mandatory = $true)][string]$Source,
    [string]$BuildDir = "cmake-build-release-mingw-brakezabundle",
    [string]$Gxx = ""
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

if (-not $Gxx) {
    $cache = Join-Path $root "$BuildDir/CMakeCache.txt"
    if (Test-Path $cache) {
        $m = Select-String -Path $cache -Pattern '^CMAKE_CXX_COMPILER:\w+=(.+)$' | Select-Object -First 1
        if ($m) { $Gxx = $m.Matches[0].Groups[1].Value }
    }
    if (-not $Gxx) { $Gxx = "g++" }
}

$implib = Join-Path $root "$BuildDir/libBrakeza3D.dll.a"
if (-not (Test-Path $implib)) { throw "No existe ${implib} : compila el motor con BRAKEZA_PLUGINS=ON" }

$src  = Resolve-Path (Join-Path $root $Source)
$name = [IO.Path]::GetFileNameWithoutExtension($src)
$out  = Join-Path $PSScriptRoot "bin"
New-Item -ItemType Directory -Force $out | Out-Null
$dll  = Join-Path $out "$name.dll"

# Cabeceras de las librerias del motor (Vertex3D incluye <vector3.h> de Assimp, etc.): las mismas rutas que el CMake del motor
$tcInclude = $null
if ($Gxx -ne "g++") { $tcInclude = Join-Path (Split-Path -Parent (Split-Path -Parent $Gxx)) "include" }

$flags = @("-std=c++17", "-shared", "-O2", "-w", "-Wa,-mbig-obj", "-DSOL_LUAJIT=1",
           "-I$root", "-I$root/imgui", "-I$root/include/GUI/imgui-node-editor-master", "-I$root/third_party/luajit/include", "-I$root/third_party/luajit/include/lua5.2", "-I$root/third_party/miniaudio")
if ($tcInclude) { $flags += @("-I$tcInclude/assimp", "-I$tcInclude/bullet", "-I$tcInclude/SDL2") }
Write-Host "[plugin] $Gxx -> $dll"
& $Gxx @flags $src $implib -o $dll
if ($LASTEXITCODE -ne 0) { throw "Fallo la compilacion de $name" }
Write-Host "[plugin] OK: $dll (se carga al iniciar el motor)"
