#include "settings.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const MODE_NAMES[MODES] = {"eco", "app-dmr", "app-ysf"};

const char *const SETTING_KEYS[] = {
    "mode", "callsign", "dmr_server", "dmr_port", "dmr_id", "dmr_password",
    "dmr_tg", "dmr_slot", "dmr_options", "ysf_server", "ysf_port", "ysf_dgid",
    "web_password", NULL};

void settings_defaults(struct settings *s)
{
    memset(s, 0, sizeof(*s));
    s->dmr_port = 62031;
    s->dmr_slot = 2;
    strcpy(s->dmr_options, "auto");
    s->ysf_port = 42000;
}

static const char *number(const char *v, uint32_t min, uint32_t max,
                          uint32_t *out)
{
    size_t n = strlen(v);
    if (!n || n > 9 || strspn(v, "0123456789") != n) {
        return "debe ser un numero";
    }
    uint32_t x = strtoul(v, NULL, 10);
    if (x < min || x > max) {
        return "numero fuera de rango";
    }
    *out = x;
    return NULL;
}

static const char *text(const char *v, char *out, size_t size, bool spaces)
{
    if (strlen(v) >= size) {
        return "demasiado largo";
    }
    for (const char *c = v; *c; c++) {
        if ((unsigned char)*c < 32 || (!spaces && isspace((unsigned char)*c))) {
            return "tiene espacios o signos que no valen";
        }
    }
    strcpy(out, v);
    return NULL;
}

/* nombre o IP, sin http:// ni puerto */
static const char *host(const char *v, char *out, size_t size)
{
    for (const char *c = v; *c; c++) {
        if (!isalnum((unsigned char)*c) && !strchr(".-_", *c)) {
            return "solo el nombre o la IP, sin http:// ni puerto";
        }
    }
    return text(v, out, size, false);
}

const char *settings_set(struct settings *s, const char *key,
                         const char *value)
{
    uint32_t n;
    const char *bad;
    if (!strcmp(key, "mode")) {
        for (int i = 0; i < MODES; i++) {
            if (!strcmp(value, MODE_NAMES[i])) {
                s->mode = i;
                return NULL;
            }
        }
        return "modo desconocido";
    } else if (!strcmp(key, "callsign")) {
        char up[sizeof(s->callsign)];
        for (const char *c = value; *c; c++) {
            if (!isalnum((unsigned char)*c) && !strchr("-/", *c)) {
                return "solo letras, cifras, - y /";
            }
        }
        if ((bad = text(value, up, sizeof(up), false))) {
            return bad;
        }
        for (char *c = up; *c; c++) {
            *c = toupper((unsigned char)*c);
        }
        strcpy(s->callsign, up);
        return NULL;
    } else if (!strcmp(key, "dmr_server")) {
        return host(value, s->dmr_server, sizeof(s->dmr_server));
    } else if (!strcmp(key, "dmr_port")) {
        if (!(bad = number(value, 1, 65535, &n))) {
            s->dmr_port = n;
        }
        return bad;
    } else if (!strcmp(key, "dmr_id")) {
        if (!*value) {
            s->dmr_id = 0;
            return NULL;
        }
        if (!(bad = number(value, 0, 999999999, &n))) {
            s->dmr_id = n;
        }
        return bad;
    } else if (!strcmp(key, "dmr_password")) {
        return text(value, s->dmr_password, sizeof(s->dmr_password), true);
    } else if (!strcmp(key, "dmr_tg")) {
        if (!*value) {
            s->dmr_tg = 0;
            return NULL;
        }
        if (!(bad = number(value, 0, 16777215, &n))) {
            s->dmr_tg = n;
        }
        return bad;
    } else if (!strcmp(key, "dmr_slot")) {
        if (!(bad = number(value, 1, 2, &n))) {
            s->dmr_slot = n;
        }
        return bad;
    } else if (!strcmp(key, "dmr_options")) {
        return text(value, s->dmr_options, sizeof(s->dmr_options), true);
    } else if (!strcmp(key, "ysf_server")) {
        return host(value, s->ysf_server, sizeof(s->ysf_server));
    } else if (!strcmp(key, "ysf_port")) {
        if (!(bad = number(value, 1, 65535, &n))) {
            s->ysf_port = n;
        }
        return bad;
    } else if (!strcmp(key, "ysf_dgid")) {
        if (!(bad = number(value, 0, 99, &n))) {
            s->ysf_dgid = n;
        }
        return bad;
    } else if (!strcmp(key, "web_password")) {
        if (strlen(value) < 8) {
            return "al menos 8 caracteres";
        }
        return text(value, s->web_password, sizeof(s->web_password), true);
    }
    return "ajuste desconocido";
}

void settings_get(const struct settings *s, const char *key,
                  char out[SETTING_MAX])
{
    const struct {
        const char *key, *text;
        uint32_t number;
    } all[] = {
        {"mode", MODE_NAMES[s->mode], 0}, {"callsign", s->callsign, 0},
        {"dmr_server", s->dmr_server, 0}, {"dmr_port", NULL, s->dmr_port},
        {"dmr_id", NULL, s->dmr_id}, {"dmr_password", s->dmr_password, 0},
        {"dmr_tg", NULL, s->dmr_tg}, {"dmr_slot", NULL, s->dmr_slot},
        {"dmr_options", s->dmr_options, 0}, {"ysf_server", s->ysf_server, 0},
        {"ysf_port", NULL, s->ysf_port}, {"ysf_dgid", NULL, s->ysf_dgid},
        {"web_password", s->web_password, 0}};
    out[0] = 0;
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        if (!strcmp(key, all[i].key)) {
            if (all[i].text) {
                snprintf(out, SETTING_MAX, "%s", all[i].text);
            } else {
                snprintf(out, SETTING_MAX, "%lu", (unsigned long)all[i].number);
            }
        }
    }
}

size_t json_text(char *out, size_t max, const char *t)
{
    size_t n = 0;
    if (max < 3) {
        return 0;
    }
    out[n++] = '"';
    for (; *t && n + 8 < max; t++) {
        unsigned char c = *t;
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = c;
        } else if (c < 32 || c > 126) {   /* lo que venga de la red */
            n += snprintf(out + n, max - n, "\\u%04x", c);
        } else {
            out[n++] = c;
        }
    }
    out[n++] = '"';
    out[n] = 0;
    return n;
}

size_t settings_json(const struct settings *s, char *out, size_t max)
{
    char call[80], dmr[200], options[400], ysf[200];
    json_text(call, sizeof(call), s->callsign);
    json_text(dmr, sizeof(dmr), s->dmr_server);
    json_text(options, sizeof(options), s->dmr_options);
    json_text(ysf, sizeof(ysf), s->ysf_server);
    return snprintf(out, max,
        "{\"mode\":\"%s\",\"callsign\":%s,\"dmr_server\":%s,\"dmr_port\":%u,"
        "\"dmr_id\":%lu,\"dmr_tg\":%lu,\"dmr_slot\":%u,\"dmr_options\":%s,"
        "\"dmr_password_set\":%s,\"ysf_server\":%s,\"ysf_port\":%u,"
        "\"ysf_dgid\":%u}", MODE_NAMES[s->mode], call, dmr, s->dmr_port,
        (unsigned long)s->dmr_id, (unsigned long)s->dmr_tg, s->dmr_slot,
        options, s->dmr_password[0] ? "true" : "false", ysf, s->ysf_port,
        s->ysf_dgid);
}
