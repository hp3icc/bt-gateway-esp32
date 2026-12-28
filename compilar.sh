#!/bin/bash
# Compila cada variante (o solo la que se diga) y la deja en firmware/, listas para grabar en 0x0.
# Necesita ESP-IDF 5.5 cargado (. export.sh)
set -e
cd "$(dirname "$0")"
mkdir -p firmware
version=$(sed -n 's/.*PROJECT_VER "\(.*\)".*/\1/p' CMakeLists.txt)
[ -n "$1" ] || rm -f firmware/*.bin
for tipo in devkit devkit-cvsd zum zum-cvsd; do
    extra=""
    [[ $tipo == zum* ]] && extra+=";sdkconfig.zum"
    [[ $tipo == *cvsd ]] && extra+=";sdkconfig.cvsd"
    [[ -z $1 || $1 == "$tipo" ]] || continue
    idf.py -B "build-$tipo" -DSDKCONFIG="build-$tipo/sdkconfig" \
        -DSDKCONFIG_DEFAULTS="sdkconfig.defaults$extra" build
    (cd "build-$tipo" && python -m esptool --chip esp32 merge-bin \
        -o "../firmware/bt-gateway-esp32-$version-$tipo.bin" @flash_args)
    # solo el programa, para 0x10000: conserva los ajustes y el telefono
    [[ $tipo != zum* ]] || cp "build-$tipo/bt-gateway-esp32.bin" \
        "firmware/bt-gateway-esp32-$version-$tipo-actualizar.bin"
done
(cd firmware && sha256sum ./*.bin > sha256.txt)
