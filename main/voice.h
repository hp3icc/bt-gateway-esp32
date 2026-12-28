/* Grabar y repetir la voz. En el DevKit se guarda tal cual; en la ZUM pasa
 * por el AMBE3000, como hara con DMR y YSF. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

void voice_begin(void);
bool voice_ready(void);                   /* se puede grabar */
void voice_tick(void);                    /* cada 5 ms */
void voice_clear(void);
bool voice_record(const int16_t *x);      /* 20 ms; false: ya no cabe mas */
float voice_recorded(void);               /* segundos */
void voice_replay(void);                  /* preparar la repeticion */
void voice_mic(int16_t *x, int n);        /* desde la tarea de Bluetooth */
bool voice_played(void);
void voice_status(void);                  /* al registro */

/* Solo en la ZUM: tramas AMBE de 9 bytes, como las de DMR */
bool voice_take(uint8_t *ambe9);          /* saca una de las grabadas */
bool voice_coming(void);                  /* quedan por codificar */
bool voice_put(const uint8_t *ambe9);     /* mete una para repetirla */
void voice_more(bool on);                 /* aun van a llegar mas */
