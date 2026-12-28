/* Lo que se ve en la pantalla de 128x64. Solo dibuja en memoria. */
#pragma once
#include <stdint.h>

#include "gateway.h"

#define SCREEN_W 128
#define SCREEN_PAGES 8                    /* filas de 8 puntos */

/* seconds: reloj, para alternar los textos que no caben */
void screen_draw(uint8_t fb[SCREEN_PAGES][SCREEN_W],
                 const struct gateway_status *g, int seconds);
