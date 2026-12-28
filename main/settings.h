/* Ajustes: se guardan en la placa y se cambian en la pagina web. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum mode { MODE_ECHO, MODE_DMR, MODE_YSF, MODES };
extern const char *const MODE_NAMES[MODES];

struct settings {
    uint8_t mode;
    char callsign[11];
    char dmr_server[64];
    uint16_t dmr_port;
    uint32_t dmr_id;                      /* 7 cifras, o 9 con el equipo */
    char dmr_password[64];
    uint32_t dmr_tg;
    uint8_t dmr_slot;
    char dmr_options[128];                /* auto, no, o el texto */
    char ysf_server[64];
    uint16_t ysf_port;
    uint8_t ysf_dgid;
    char web_password[33];
};

#define SETTING_MAX 128
extern const char *const SETTING_KEYS[];  /* termina en NULL */

void settings_defaults(struct settings *s);
/* Cambia un ajuste por su nombre. NULL si vale; si no, que tiene de malo. */
const char *settings_set(struct settings *s, const char *key,
                         const char *value);
void settings_get(const struct settings *s, const char *key,
                  char out[SETTING_MAX]);
/* Escribe los ajustes en JSON, sin las contraseñas. */
size_t settings_json(const struct settings *s, char *out, size_t max);
size_t json_text(char *out, size_t max, const char *text);  /* con comillas */
