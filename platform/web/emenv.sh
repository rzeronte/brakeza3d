# Entorno de Emscripten para Git Bash: source platform/web/emenv.sh
# (emsdk_env.bat falla con rutas del PATH que llevan '&'). emsdk vive en .worktrees/emsdk, junto a este worktree.
_here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export EMSDK="${EMSDK:-$(cd "$_here/../../../emsdk" && pwd)}"
export EMSDK_NODE="$EMSDK/node/24.19.0_64bit/node.exe"
export EMSDK_PYTHON="$EMSDK/python/3.13.3_64bit/python.exe"
export EM_CONFIG="$EMSDK/.emscripten"
export PATH="$EMSDK:$EMSDK/upstream/emscripten:$EMSDK/node/24.19.0_64bit:$EMSDK/python/3.13.3_64bit:$PATH"
# Python de emsdk sin certificados de Windows: los ports se descargan con el bundle de Git
[ -f "/c/Program Files/Git/mingw64/etc/ssl/certs/ca-bundle.crt" ] && export SSL_CERT_FILE="C:/Program Files/Git/mingw64/etc/ssl/certs/ca-bundle.crt"
unset _here
