/* Lo que la pagina web necesita del programa principal. */
#pragma once
#include <stdbool.h>

#include "link.h"
#include "settings.h"

struct gateway_status {
    int mode;
    const char *state;                    /* libre, app, telefono... */
    bool phone, keyboard, music, mic;
    bool cable, rotated;
    int brightness;
    /* para saber que falla con cada telefono: dBFS del ultimo segundo */
    int call_level, music_level;
    bool wide;                            /* voz de alta calidad (mSBC) */
    int flow;                             /* como bt_voice_flow() */
    bool mic_refused;                     /* no abrio el microfono al pedirlo */
    int pairing;                          /* como bt_pairing() */
    int reset_in;                         /* segundos para borrar todo; 0: no */
    char where[32];                       /* TG o sala */
    char address[16];
    struct link_status link;
};
void gateway_get(struct gateway_status *out);
void gateway_settings(struct settings *out);
/* Guarda y pone en marcha. restart: cambio la red y la placa se reinicia. */
bool gateway_apply(const struct settings *s, bool *restart);
void gateway_erase(void);                 /* todo como de fabrica */
void gateway_phone(bool pair);            /* emparejar otro, u olvidarlo */
