/* Los ajustes en la memoria de la placa. */
#pragma once
#include "settings.h"

void store_load(struct settings *s);      /* crea la clave web si no hay */
bool store_save(const struct settings *s);
