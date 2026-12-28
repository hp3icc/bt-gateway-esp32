#!/bin/bash
# Compila las dos variantes y las deja en firmware/, listas para grabar en 0x0.
# Necesita ESP-IDF 5.5 cargado (. export.sh)
set -e
cd "$(dirname "$0")"
mkdir -p firmware
version=$(sed -n 's/.*PROJECT_VER "\(.*\)".*/\1/p' CMakeLists.txt)
rm -f firmware/*.bin
for voz in msbc cvsd; do
    extra=""
    [ "$voz" = cvsd ] && extra=";sdkconfig.cvsd"
    idf.py -B "build-$voz" -DSDKCONFIG="build-$voz/sdkconfig" \
        -DSDKCONFIG_DEFAULTS="sdkconfig.defaults$extra" build
    (cd "build-$voz" && python -m esptool --chip esp32 merge-bin \
        -o "../firmware/bt-gateway-esp32-$version-$voz.bin" @flash_args)
done
(cd firmware && sha256sum ./*.bin > sha256.txt)
