/* Bluetooth: auricular (HFP), musica (A2DP) y teclado (HID) a la vez. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "sdkconfig.h"

struct bt_state {
    bool hfp;                     /* perfil de llamadas conectado */
    bool sco;                     /* el telefono abrio la voz en 2 sentidos */
    bool wide;                    /* voz de banda ancha (mSBC) */
    bool a2dp;                    /* perfil de musica conectado */
    bool hid;                     /* teclado conectado */
};
extern volatile struct bt_state bt;

int bt_voice_flow(void);          /* % de la voz que llega; -1: canal cerrado */

/* Las pone main.c. Se llaman desde las tareas de Bluetooth: deben ser breves.
 * El audio va a 8 kHz mono. */
void on_phone_audio(const int16_t *x, int n, bool call);
void on_mic_needed(int16_t *x, int n);

void bt_start(const char *name);
void bt_tick(void);               /* una vez por segundo: reconexion */
bool bt_key(bool down);           /* F11 */
void bt_open_voice(void);         /* pedirle al telefono que abra la voz */
void bt_listening(bool begin);     /* medir el enlace mientras habla la app */
void bt_pair(void);               /* 2 minutos para emparejar otro telefono */
int bt_pairing(void);             /* segundos que quedan; -1: sin telefono */
void bt_forget(void);             /* borrar los telefonos emparejados */
#if CONFIG_SIMULATOR
void bt_simulate(int key);        /* bt_sim.c: ordenes al telefono falso */
#endif
void bt_report(void);             /* calidad del enlace, al registro */
