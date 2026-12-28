#include "screen.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "font.h"

static void letter(uint8_t fb[SCREEN_PAGES][SCREEN_W], int x, int y, char c,
                   const uint8_t *font, int w, int h)
{
    int bytes = (h + 7) / 8;
    if (c < 32 || c > 126) {
        c = '?';
    }
    const uint8_t *g = font + (c - 32) * w * bytes;
    for (int i = 0; i < w; i++) {
        for (int j = 0; j < h; j++) {
            int px = x + i, py = y + j;
            if (px >= 0 && px < SCREEN_W && py >= 0 && py < 8 * SCREEN_PAGES &&
                g[i * bytes + j / 8] >> (j % 8) & 1) {
                fb[py / 8][px] |= 1 << (py % 8);
            }
        }
    }
}

static void small(uint8_t fb[SCREEN_PAGES][SCREEN_W], int x, int y,
                  const char *t)
{
    for (; *t; t++, x += 6) {
        letter(fb, x, y, *t, FONT_6X12, 6, 12);
    }
}

/* Centrado; si pasa de 10 letras, en pequeño */
static void big(uint8_t fb[SCREEN_PAGES][SCREEN_W], int y, const char *t)
{
    int n = strlen(t);
    if (n > 10) {
        small(fb, (SCREEN_W - 6 * n) / 2, y + 6, t);
        return;
    }
    for (int x = (SCREEN_W - 12 * n) / 2; *t; t++, x += 12) {
        letter(fb, x, y, *t, FONT_12X24, 12, 24);
    }
}

void screen_draw(uint8_t fb[SCREEN_PAGES][SCREEN_W],
                 const struct gateway_status *g, int seconds)
{
    static const char *const TITLES[MODES] = {"ECO", "APP DMR", "APP YSF"};
    char text[32];
    const char *main_text, *line = "";
    bool net = g->mode != MODE_ECHO;
    memset(fb, 0, SCREEN_PAGES * SCREEN_W);

    if (g->reset_in) {                    /* boton mantenido */
        small(fb, 4, 0, "BORRAR TODO EN");
        snprintf(text, sizeof(text), "%d", g->reset_in);
        big(fb, 18, text);
        small(fb, 4, 51, "suelta para cancelar");
        return;
    }
    small(fb, 0, 0, TITLES[g->mode]);
    const char *phone = !g->phone ? "sin telefono"
                        : !g->keyboard ? "sin tecla" : "BT";
    small(fb, SCREEN_W - 6 * (int)strlen(phone), 0, phone);
    for (int x = 0; x < SCREEN_W; x++) {
        fb[1][x] |= 1 << 5;
    }

    if (net && g->link.talker[0]) {
        main_text = g->link.talker;
    } else if (net && g->link.sending && !g->link.announcing) {
        main_text = "TX";
    } else if (g->pairing) {
        main_text = "Emparejar";
    } else if (!strcmp(g->state, "app")) {
        main_text = "Habla app";
    } else if (!strcmp(g->state, "telefono")) {
        main_text = "A la app";
    } else if (net && !g->link.online) {
        main_text = "Sin enlace";
    } else {
        main_text = "Libre";
    }
    big(fb, 17, main_text);

    if (g->pairing > 0) {
        snprintf(text, sizeof(text), "bt-gateway-esp32 %d", g->pairing);
    } else if (g->pairing) {
        snprintf(text, sizeof(text), "bt-gateway-esp32");
    } else if (net && !g->link.online) {
        line = g->link.problem;
        int extra = (int)strlen(line) - 21;
        if (extra > 0 && seconds / 3 % 2) {
            line += extra;                /* el resto, por turnos */
        }
        snprintf(text, sizeof(text), "%.21s", line);
    } else {
        snprintf(text, sizeof(text), "%.21s", g->where);
    }
    small(fb, 0, 41, text);
    small(fb, 0, 52, g->address[0] ? g->address
                     : g->cable ? "pidiendo direccion" : "sin cable de red");
}
