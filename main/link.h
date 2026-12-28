/* Conexion con un servidor DMR (Homebrew) o un reflector YSF: entrar,
 * mantenerse, volver a entrar, enviar con ritmo y recibir. Se comporta como
 * net.py, dmr.py e ysf.py de bt-gateway. Todo ocurre en link_tick(). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "settings.h"

struct link_status {
    bool online, sending, announcing;
    char problem[64];                     /* por que no esta conectado */
    char talker[16];                      /* quien habla; "" si nadie */
};

void link_start(const struct settings *s);     /* o cambiar los ajustes */
void link_stop(void);                          /* se despide */
void link_tick(int64_t ms);                    /* cada 5 ms */
void link_get(struct link_status *out);

/* app -> red */
bool link_send(void);                     /* empieza a hablar la app */
void link_send_end(void);
bool link_sending(void);                  /* aun queda por enviar */

/* --- lo que pone cada programa que lo usa */
/* 0: aun no se sabe; 1: ip en orden de red; -1: no se encuentra */
int link_resolve(const char *host, uint32_t *ip);
uint32_t link_random(void);
void link_sha256(const uint8_t *data, size_t n, uint8_t out[32]);
bool link_take(uint8_t *ambe9);           /* siguiente trama de la app */
bool link_coming(void);                   /* hay tramas a medio codificar */
bool link_voice(const uint8_t *ambe9);    /* voz de la red */
void link_voice_end(void);
