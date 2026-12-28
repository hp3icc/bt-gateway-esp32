# bt-gateway-esp32

Versión de [bt-gateway](https://github.com/hp3icc/bt-gateway) para ESP32, sin Raspberry: une una app PTT de Android con DMR o YSF.

**Instalar desde el navegador: <https://hp3icc.github.io/bt-gateway-esp32/>** (Chrome o Edge, en un PC)

**Estado: 1.1.2.** Probado en una ZUM AMBE real: Bluetooth, AMBE3000, red por DHCP, pantalla OLED, los modos eco, APP DMR y APP YSF con
audio en los dos sentidos, e instalar y restaurar el original con el flasheador. Pasan las pruebas en un PC, pero **aún sin confirmar en
la placa**: la dirección fija, el borrado completo con el botón AP y actualizar conservando los ajustes.

| Equipo probado | PTT | Audio |
|---|---|---|
| Inrico S200, Android 7.0 | Bien | Bien en los dos sentidos |
| Teléfono con Android 14 | Bien | Bien en los dos sentidos |
| Equipo con Android 8 | Bien | Sin audio; depende del equipo, no de la versión de Android |

| Archivo en `firmware/` | Placa | Se graba en |
|---|---|---|
| `bt-gateway-esp32-1.1.2-zum-actualizar.bin` | ZUM AMBE que ya tiene bt-gateway-esp32 | `0x10000` |
| `bt-gateway-esp32-1.1.2-zum.bin` | ZUM AMBE, la primera vez | `0x0` |
| `bt-gateway-esp32-1.1.2-devkit.bin` | ESP32 DevKit V1 (solo eco) | `0x0` |

El de actualizar conserva los ajustes y el teléfono emparejado. Los que terminan en `-cvsd` usan la voz Bluetooth sencilla: solo
hacen falta si la voz se corta.

## Desde el navegador

`docs/index.html` es un flasheador en un solo archivo, con el firmware dentro. Ábrelo con **Chrome o Edge en un PC**, con la ZUM AMBE
conectada por USB. Permite guardar una copia del firmware original, instalar, actualizar conservando los ajustes, y restaurar esa
copia. Quien no tenga copia puede descargar la 1.3 o la 1.4 de [ZUM Radio](https://zumradio.com/downloads.html) y elegir el zip tal
cual, o usar el [instalador de PA7LIM](https://www.pa7lim.nl/zumambe/) para la 1.4 y la 1.5. Ningún archivo sale del PC. Lo que sigue es lo mismo, desde la consola.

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
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash 0x0 bt-gateway-esp32-1.1.2-zum.bin
```

Para actualizar (fíjate en `0x10000`):

```
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash 0x10000 bt-gateway-esp32-1.1.2-zum-actualizar.bin
```

## Configurar

1. Conecta el cable de red. La pantalla OLED muestra la dirección de la placa; sin pantalla, búscala en tu router como
   `bt-gateway-esp32`.
2. Abre esa dirección en un navegador de la misma red y entra con la contraseña **`12345678`**. Cámbiala: es igual en todas las placas.
3. Rellena los ajustes y pulsa **Guardar**. Se aplican al momento; si cambias la red, la placa se reinicia.
4. En el teléfono, empareja **bt-gateway-esp32** y pon **F11** como tecla de hablar en la app.

Sin entrar, la página solo muestra el estado. Los ajustes quedan en la memoria de la placa; no hace falta microSD. Las contraseñas
se guardan sin cifrar: quien tenga la placa en la mano puede leerlas. La página usa http, así que es solo para tu red local.

La red puede ser automática (DHCP) o con dirección fija. No hay wifi, a propósito: compartiría la única radio con la voz Bluetooth.

La pantalla OLED es opcional: sin ella, o si se desconecta en marcha, todo lo demás funciona igual. Viene con brillo medio y se
atenúa al mínimo tras 5 minutos sin voz; se cambia desde la página.

### El botón AP

| Botón | Qué hace |
|---|---|
| Un toque | Envía 5 segundos de pitidos a la app, para probar el audio y la tecla |
| Dos toques | Permite emparejar otro teléfono durante 2 minutos |
| Mantenido 10 segundos | **Borra todo**: ajustes, contraseñas, dirección fija y teléfono emparejado |

Desde el segundo 3, la pantalla muestra la cuenta atrás y la luz parpadea rápido; si lo sueltas antes, no borra nada. También se puede
borrar desde la página web. Después, borra también **bt-gateway-esp32** en el Bluetooth del teléfono y vuelve a emparejar.

### El teléfono

La placa usa un solo teléfono. Para cambiarlo, da **dos toques** al botón AP, o usa **Emparejar otro** en la página, y busca
**bt-gateway-esp32** en el teléfono nuevo. El anterior se borra cuando el nuevo queda emparejado; si en 2 minutos no llega ninguno,
sigue el de antes. **Olvidar teléfono**, en la página, lo borra al momento.

Si el teléfono borra la placa en sus ajustes, la placa lo detecta en su siguiente intento de conexión, lo olvida y queda visible para
emparejar. Fuera de esos momentos no es visible ni acepta a nadie.

### Si la app detecta el PTT pero no hay audio

La tecla y el sonido van por conexiones distintas. En la página, abre **Audio del teléfono**: dice si están conectadas las llamadas y
la multimedia, si el teléfono abrió el micrófono Bluetooth y con qué nivel suena la app. En el teléfono, revisa que **Llamadas** y
**Audio multimedia** estén activas para `bt-gateway-esp32`, que la app tenga permiso de Bluetooth o «Dispositivos cercanos» y de
micrófono, que use el audio Bluetooth y que el volumen no esté bajo.

### Los modos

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
4. En *Flash Address* pon `0x0` y elige `firmware/bt-gateway-esp32-1.1.2-devkit.bin`.
5. Pulsa **Program** y, al terminar, el botón **EN** de la placa.

O desde Linux o una Raspberry:

```
pip install esptool
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash 0x0 firmware/bt-gateway-esp32-1.1.2-devkit.bin
```

Para ver el registro, usa *Console* a 115200 en la misma página, o `python3 -m serial.tools.miniterm /dev/ttyUSB0 115200`.

## La prueba del eco

1. Apaga la Raspberry de bt-gateway o desconecta el teléfono de ella, para que no compitan.
2. En el teléfono, empareja **bt-gateway-esp32**. En sus ajustes deben quedar activas llamadas, multimedia y dispositivo de entrada.
3. La luz azul (en la ZUM, la del pin 27) debe quedar fija: auricular y teclado conectados.
4. En la app PTT, asigna **F11** como tecla de hablar (la misma que con bt-gateway).
5. **Tono:** un toque en **BOOT** (en la ZUM, **AP**). La app debe transmitir 5 segundos de pitidos limpios.
6. **Eco:** cuando alguien hable en la app, la placa graba hasta 8 segundos (30 en la ZUM) y, al callar, los devuelve con F11 pulsada.
7. Déjalo 10 minutos con la app abierta y repite.

Usa una sala de eco o privada: la placa contesta a todo lo que oye.

| Luz azul | Significa |
|---|---|
| Parpadeo lento | Sin teléfono: se puede emparejar |
| Parpadeo rápido | Conectado a medias: falta el auricular o el teclado |
| Fija | Lista |
| Parpadeo muy rápido | Transmitiendo |

En la consola, `e` muestra el estado y `x` olvida los teléfonos emparejados (bórralo también en el teléfono).

Con el micrófono Bluetooth abierto, el registro dice cada minuto cómo va el enlace:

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
gcc -Imain tests/test_screen.c main/{screen,settings}.c -o /tmp/p && /tmp/p
python3 tests/test_link.py
```

El flasheador se crea con `./flasher/construir.sh`, después de compilar; `tests/test_flasher.py` lo prueba en Chromium contra un ESP32
emulado. `tests/test_bt.c` prueba el emparejamiento con las cabeceras de ESP-IDF; la orden está al comienzo del archivo.

La que lleva `CONFIG_BOARD_ZUM` necesita un AMBEServer en el puerto UDP 2460 del mismo equipo, por ejemplo el de emu-ambe-neo:
`ambeserver -s 2460 -m 4`. `tests/test_qemu.py` prueba el firmware entero en el emulador QEMU de Espressif, compilado con
`-DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.zum;sdkconfig.sim"`.

## Licencia

GPL-3.0. Los pines de la ZUM AMBE salen de [ZUM_AMBEServer](https://github.com/tarxvftech/ZUM_AMBEServer). El firmware incluye ESP-IDF, de Espressif (Apache-2.0). La fuente de la pantalla es
[Spleen](https://github.com/fcambus/spleen) (BSD-2-Clause, `LICENSE-spleen.txt`).
