/* Tramas DMR de voz para el protocolo Homebrew (paquetes DMRD).
 *
 * Pasado a C de bt-gateway, que lo adapto de adn-player (Rodrigo Perez,
 * CE5RPY; GPL-3.0-or-later), que parte de dmr_utils3 / ipsc2hbpc (N0MJS,
 * G4KLX). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DMR_PACKET 55
#define DMR_LOGIN 302
enum { DMR_HEADER = 1, DMR_TERMINATOR = 2 };

struct dmr_call {
    uint8_t head[10];                     /* origen, destino y equipo */
    uint8_t slot;
    uint8_t stream[4];
    uint8_t seq, burst;
    uint8_t lc[2][196];                   /* cabecera y cierre, en bits */
    uint8_t part[5][32];                  /* LC incrustado, rafagas B a F */
};
void dmr_begin(struct dmr_call *c, uint32_t src, uint32_t tg, uint32_t peer,
               int slot, uint32_t stream);
void dmr_control(struct dmr_call *c, int kind, uint8_t *out);
void dmr_voice(struct dmr_call *c, const uint8_t *ambe27, uint8_t *out);

struct dmr_rx {
    uint32_t src, dst;
    uint8_t stream[4];
    bool private_call, voice, control;
    uint8_t type;
    uint8_t ambe[27];
};
bool dmr_parse(const uint8_t *p, size_t n, struct dmr_rx *r);

void dmr_login(uint8_t *out, uint32_t peer, const char *callsign,
               const char *location);
