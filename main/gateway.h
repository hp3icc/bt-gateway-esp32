/* Lo que la pagina web necesita del programa principal. */
#pragma once
#include <stdbool.h>

#include "link.h"
#include "settings.h"

struct gateway_status {
    int mode;
    const char *state;                    /* libre, app, telefono... */
    bool phone, keyboard, music, mic;
    struct link_status link;
};
void gateway_get(struct gateway_status *out);
void gateway_settings(struct settings *out);
bool gateway_apply(const struct settings *s);  /* guarda y pone en marcha */
