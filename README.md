# bt-gateway-esp32

Versión de [bt-gateway](https://github.com/hp3icc/bt-gateway) para ESP32, sin Raspberry: une una app PTT de Android con DMR o YSF.

**Estado: 0.1.0, etapa 1.** Todavía no hay DMR ni YSF. Este firmware solo comprueba si el Bluetooth del ESP32 sirve para el
proyecto. Pasa las pruebas en un PC, con un teléfono simulado, pero **no se ha probado en una placa**.

| Etapa | Placa | Qué hace |
|---|---|---|
| **1. Bluetooth** | ESP32 DevKit V1 | Auricular, música y tecla PTT a la vez, con un eco |
| 2. Codec y red | ZUM AMBE | AMBE3000 y Ethernet |
| 3. APP DMR y APP YSF | ZUM AMBE | Los dos modos en un solo firmware |
| 4. Uso diario | ZUM AMBE | Página de ajustes, pantalla y reconexión |

> **No grabes este firmware en la ZUM AMBE.** Es para el DevKit V1. Antes de tocar la ZUM hay que guardar una copia de su firmware.

## Grabar el DevKit V1

Desde el navegador, sin instalar nada:

1. Conecta la placa por USB, con un cable que lleve datos.
2. Abre <https://espressif.github.io/esptool-js/> en Chrome o Edge, en un PC.
3. En *Program*, elige 460800 baudios, pulsa **Connect** y selecciona el puerto de la placa. Si no conecta, mantén pulsado **BOOT**
   mientras lo intentas. Si no aparece ningún puerto, falta el controlador del chip USB (CP2102 o CH340).
4. En *Flash Address* pon `0x0` y elige `firmware/bt-gateway-esp32-0.1.0-msbc.bin`.
5. Pulsa **Program** y, al terminar, el botón **EN** de la placa.

O desde Linux o una Raspberry:

```
pip install esptool
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash 0x0 firmware/bt-gateway-esp32-0.1.0-msbc.bin
```

Para ver el registro, usa *Console* a 115200 en la misma página, o `python3 -m serial.tools.miniterm /dev/ttyUSB0 115200`.

## La prueba

1. Apaga la Raspberry de bt-gateway o desconecta el teléfono de ella, para que no compitan.
2. En el teléfono, empareja **bt-gateway-esp32**. En sus ajustes deben quedar activas llamadas, multimedia y dispositivo de entrada.
3. La luz azul debe quedar fija: auricular y teclado conectados.
4. En la app PTT, asigna **F11** como tecla de hablar (la misma que con bt-gateway).
5. **Tono:** mantén pulsado **BOOT**. La app debe transmitir pitidos limpios mientras lo pulses.
6. **Eco:** cuando alguien hable en la app, la placa graba hasta 8 segundos y, al callar, los devuelve con F11 pulsada.
7. Déjalo 10 minutos con la app abierta y repite.

Usa una sala de eco o privada: la placa contesta a todo lo que oye.

| Luz azul | Significa |
|---|---|
| Parpadeo lento | Sin teléfono: se puede emparejar |
| Parpadeo rápido | Conectado a medias: falta el auricular o el teclado |
| Fija | Lista |
| Parpadeo muy rápido | Transmitiendo |

En la consola, `e` muestra el estado y `x` olvida los teléfonos emparejados (bórralo también en el teléfono).

Con el micrófono Bluetooth abierto, el registro dice cada 10 segundos cómo va el enlace:

```
voz abierta 10 s: llega el 100.0 %, sale el 100.0 %, mayor pausa 12 ms
paquetes de voz: 1333 recibidos, 0 danados, 0 vacios, 0 perdidos; 1333 enviados, 0 descartados
```

Si la voz se corta, prueba el otro archivo, `-cvsd.bin`: usa la voz Bluetooth sencilla, de menos calidad pero con menos trabajo.

## Compilar

Con [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/get-started/) 5.5: `./compilar.sh`. Las pruebas corren en
un PC:

```
gcc -Imain tests/test_audio.c main/audio.c -lm -o /tmp/a && /tmp/a
gcc -Itests/stubs -Imain tests/test_echo.c main/audio.c -lm -o /tmp/e && /tmp/e
```

## Licencia

GPL-3.0. El firmware incluye ESP-IDF, de Espressif (Apache-2.0).
