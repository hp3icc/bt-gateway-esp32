# bt-gateway-esp32

Versión de [bt-gateway](https://github.com/hp3icc/bt-gateway) para ESP32, sin Raspberry: une una app PTT de Android con DMR o YSF.

**Estado: 0.3.0, etapa 3.** Primeros modos **APP DMR** y **APP YSF**. En una ZUM AMBE real están confirmados el Bluetooth, el
AMBE3000, el eco y la red. Los dos modos nuevos y la página web pasan las pruebas en un emulador, con servidores simulados, pero
**aún no se han probado en la placa ni contra un servidor real**.

| Etapa | Placa | Qué hace |
|---|---|---|
| 1. Bluetooth (hecha) | ESP32 DevKit V1 | Auricular, música y tecla PTT a la vez, con un eco |
| 2. Codec y red (hecha) | ZUM AMBE | El mismo eco, con la voz pasando por el AMBE3000, y Ethernet |
| **3. APP DMR y APP YSF** | ZUM AMBE | Los dos modos en un solo firmware, y la página de ajustes |
| 4. Uso diario | ZUM AMBE | Pantalla, actualización por la web y mejoras |

| Archivo en `firmware/` | Placa | Se graba en |
|---|---|---|
| `bt-gateway-esp32-0.3.0-zum-actualizar.bin` | ZUM AMBE que ya tiene bt-gateway-esp32 | `0x10000` |
| `bt-gateway-esp32-0.3.0-zum.bin` | ZUM AMBE, la primera vez | `0x0` |
| `bt-gateway-esp32-0.3.0-devkit.bin` | ESP32 DevKit V1 (solo eco) | `0x0` |

El de actualizar conserva los ajustes y el teléfono emparejado. Los que terminan en `-cvsd` usan la voz Bluetooth sencilla: solo
hacen falta si la voz se corta.

## ZUM AMBE: primero, la copia de seguridad

Grabar este firmware **borra el que trae la placa**. Guarda antes una copia, desde Linux o una Raspberry:

```
pip install esptool
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 read-flash 0 ALL zum-original.bin
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 read-flash 0 ALL zum-original-2.bin
cmp zum-original.bin zum-original-2.bin && echo "copia buena"
```

No sigas si no aparece `copia buena`. Guarda el archivo en privado: puede llevar dentro la clave de tu wifi. Para volver al firmware
original:

```
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash 0x0 zum-original.bin
```

## Grabar la ZUM AMBE

La primera vez:

```
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash 0x0 bt-gateway-esp32-0.3.0-zum.bin
```

Para actualizar (fíjate en `0x10000`):

```
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash 0x10000 bt-gateway-esp32-0.3.0-zum-actualizar.bin
```

## Configurar

1. Conecta el cable de red y abre la consola a 115200.
2. Pulsa la tecla `w` en la consola: muestra la dirección y la contraseña de la web, que cada placa crea la primera vez.
3. Abre esa dirección en un navegador de la misma red, entra y rellena los ajustes. **Guardar** los aplica al momento.
4. En el teléfono: **bt-gateway-esp32** emparejado y **F11** como tecla de hablar en la app.

Sin entrar, la página solo muestra el estado. Los ajustes quedan en la memoria de la placa; no hace falta microSD. Las contraseñas
se guardan sin cifrar: quien tenga la placa en la mano puede leerlas. La página usa http, así que es solo para tu red local.

| Modo | Qué hace |
|---|---|
| APP DMR | Une la app con un TG de un servidor DMR (protocolo Homebrew) |
| APP YSF | Une la app con un reflector YSF. Transmite y recibe en DN; las estaciones en VW no se oyen todavía |
| Eco | De prueba: devuelve a la app lo que oye |

Es semidúplex: el primero que habla tiene la palabra. Ninguna transmisión pasa de 3 minutos seguidos.

La luz del pin 27 indica el Bluetooth. La del 33, en DMR y YSF, queda fija dentro del servidor y parpadea si no hay conexión.

## Grabar el DevKit V1

Desde el navegador, sin instalar nada:

1. Conecta la placa por USB, con un cable que lleve datos.
2. Abre <https://espressif.github.io/esptool-js/> en Chrome o Edge, en un PC.
3. En *Program*, elige 460800 baudios, pulsa **Connect** y selecciona el puerto de la placa. Si no conecta, mantén pulsado **BOOT**
   mientras lo intentas. Si no aparece ningún puerto, falta el controlador del chip USB (CP2102 o CH340).
4. En *Flash Address* pon `0x0` y elige `firmware/bt-gateway-esp32-0.3.0-devkit.bin`.
5. Pulsa **Program** y, al terminar, el botón **EN** de la placa.

O desde Linux o una Raspberry:

```
pip install esptool
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash 0x0 firmware/bt-gateway-esp32-0.3.0-devkit.bin
```

Para ver el registro, usa *Console* a 115200 en la misma página, o `python3 -m serial.tools.miniterm /dev/ttyUSB0 115200`.

## La prueba del eco

1. Apaga la Raspberry de bt-gateway o desconecta el teléfono de ella, para que no compitan.
2. En el teléfono, empareja **bt-gateway-esp32**. En sus ajustes deben quedar activas llamadas, multimedia y dispositivo de entrada.
3. La luz azul (en la ZUM, la del pin 27) debe quedar fija: auricular y teclado conectados.
4. En la app PTT, asigna **F11** como tecla de hablar (la misma que con bt-gateway).
5. **Tono:** mantén pulsado **BOOT** (en la ZUM, **AP**). La app debe transmitir pitidos limpios mientras lo pulses.
6. **Eco:** cuando alguien hable en la app, la placa graba hasta 8 segundos (30 en la ZUM) y, al callar, los devuelve con F11 pulsada.
7. Déjalo 10 minutos con la app abierta y repite.

Usa una sala de eco o privada: la placa contesta a todo lo que oye.

| Luz azul | Significa |
|---|---|
| Parpadeo lento | Sin teléfono: se puede emparejar |
| Parpadeo rápido | Conectado a medias: falta el auricular o el teclado |
| Fija | Lista |
| Parpadeo muy rápido | Transmitiendo |

En la consola, `e` muestra el estado, `w` la dirección y la contraseña de la web, y `x` olvida los teléfonos emparejados (bórralo también en el teléfono).

Con el micrófono Bluetooth abierto, el registro dice cada 10 segundos cómo va el enlace:

```
voz abierta 10 s: llega el 100.0 %, sale el 100.0 %, mayor pausa 12 ms
paquetes de voz: 1333 recibidos, 0 danados, 0 vacios, 0 perdidos; 1333 enviados, 0 descartados
```

En la ZUM también dice cómo va el codec: `perdidas` y `cortes` deben quedarse en 0. Los segundos `enviados` deben ser los
mismos que los `grabados`.

Después de cada voz por el micrófono Bluetooth, dice cuántos paquetes del teléfono no llegaron bien. Uno suelto se disimula; varios
seguidos se oyen como un corte. Acercar el teléfono a la placa suele bajar esa cifra:

```
de esa voz no llegaron bien 12 paquetes de 800 (1.5 %)
```

## Compilar

Con [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/get-started/) 5.5: `./compilar.sh`, o `./compilar.sh zum` para una sola placa. Las pruebas corren en
un PC:

```
gcc -Imain tests/test_audio.c main/audio.c -lm -o /tmp/a && /tmp/a
gcc -Imain tests/test_dv3k.c main/dv3k.c -o /tmp/d && /tmp/d
gcc -Itests/stubs -Imain tests/test_echo.c main/audio.c -lm -o /tmp/e && /tmp/e
gcc -DCONFIG_BOARD_ZUM=1 -Itests/stubs -Imain tests/test_echo.c main/{audio,ambe_bits,settings}.c -lm -o /tmp/z && /tmp/z
gcc -Imain tests/test_frames.c main/{dmr_frames,ysf_frames,ambe_bits}.c -o /tmp/f && /tmp/f tests/vectores.txt
python3 tests/test_link.py
```

La que lleva `CONFIG_BOARD_ZUM` necesita un AMBEServer en el puerto UDP 2460 del mismo equipo, por ejemplo el de emu-ambe-neo:
`ambeserver -s 2460 -m 4`. `tests/test_qemu.py` prueba el firmware entero en el emulador QEMU de Espressif, compilado con
`-DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.zum;sdkconfig.sim"`.

## Licencia

GPL-3.0. Los pines de la ZUM AMBE salen de [ZUM_AMBEServer](https://github.com/tarxvftech/ZUM_AMBEServer). El firmware incluye ESP-IDF, de Espressif (Apache-2.0).
