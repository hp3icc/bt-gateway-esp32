/* La pantalla y los ajustes de red. Con un argumento, guarda las pantallas
 * en ese archivo PGM.
 * gcc -Imain tests/test_screen.c main/{screen,settings}.c -o /tmp/p && /tmp/p */
#include <stdio.h>
#include <string.h>

#include "screen.h"

static int fails;
static void check(const char *what, bool ok)
{
    printf("%s  %s\n", ok ? "BIEN " : "FALLO", what);
    fails += !ok;
}

static const char *try(const char *ip, const char *mask, const char *gw,
                       const char *dns)
{
    struct settings s;
    const char *bad;
    settings_defaults(&s);
    settings_set(&s, "net_mode", "fija");
    if ((bad = settings_set(&s, "net_ip", ip)) ||
        (bad = settings_set(&s, "net_mask", mask)) ||
        (bad = settings_set(&s, "net_gateway", gw)) ||
        (bad = settings_set(&s, "net_dns", dns))) {
        return bad;
    }
    return settings_check(&s);
}

int main(int argc, char **argv)
{
    static struct gateway_status all[8] = {
        {.mode = MODE_DMR, .state = "libre", .phone = 1, .keyboard = 1,
         .link.online = 1, .where = "TG 71442", .address = "192.168.22.120"},
        {.mode = MODE_DMR, .state = "telefono", .phone = 1, .keyboard = 1,
         .link = {.online = 1, .talker = "ID 7140023"}, .where = "TG 71442",
         .address = "192.168.22.120"},
        {.mode = MODE_YSF, .state = "telefono", .phone = 1, .keyboard = 1,
         .link = {.online = 1, .talker = "HP3ICC-D32"}, .where = "DG-ID 81",
         .address = "192.168.22.120"},
        {.mode = MODE_YSF, .state = "app", .phone = 1, .keyboard = 1,
         .link = {.online = 1, .sending = 1}, .where = "DG-ID 81",
         .address = "192.168.22.120"},
        {.mode = MODE_DMR, .state = "libre", .link.problem =
             "falta poner el servidor DMR", .address = "192.168.22.120"},
        {.mode = MODE_DMR, .state = "libre", .phone = 1, .keyboard = 1,
         .link.problem = "no se encuentra el servidor (nombre o Internet)"},
        {.mode = MODE_ECHO, .state = "libre", .phone = 1, .cable = 1,
         .where = "Prueba de audio"},
        {.mode = MODE_DMR, .state = "libre", .reset_in = 7}};
    uint8_t fb[SCREEN_PAGES][SCREEN_W];
    FILE *f = argc > 1 ? fopen(argv[1], "wb") : NULL;
    if (f) {
        fprintf(f, "P5\n%d %d\n255\n", SCREEN_W, 8 * 8 * SCREEN_PAGES);
    }
    for (int i = 0; i < 8; i++) {
        int lit = 0;
        screen_draw(fb, &all[i], 3);
        for (int y = 0; y < 64; y++) {
            for (int x = 0; x < SCREEN_W; x++) {
                int on = fb[y / 8][x] >> (y % 8) & 1;
                lit += on;
                if (f) {
                    fputc(on ? 255 : 0, f);
                }
            }
        }
        check("se dibuja", lit > 200 && lit < 3000);
    }
    if (f) {
        fclose(f);
    }
    /* textos largos o raros: que no se salga (compilar con -fsanitize) */
    struct gateway_status g = all[1];
    memset(g.link.talker, 0xF1, sizeof(g.link.talker) - 1);
    g.link.online = false;
    memset(g.link.problem, 'x', sizeof(g.link.problem) - 1);
    memset(g.where, 'W', sizeof(g.where) - 1);
    for (int i = 0; i < 6; i++) {
        screen_draw(fb, &g, i);
    }

    const char *M = "255.255.255.0", *G = "192.168.1.1";
    check("IP fija normal", !try("192.168.1.50", M, G, ""));
    check("con DNS", !try("10.0.5.9", "255.255.0.0", "10.0.0.1", "8.8.8.8"));
    check("sin direccion", try("", M, G, ""));
    check("sin puerta", try("192.168.1.50", M, "", ""));
    check("otra red", try("192.168.2.50", M, G, ""));
    check("la del router", try(G, M, G, ""));
    check("la de la red", try("192.168.1.0", M, G, ""));
    check("la de todos", try("192.168.1.255", M, G, ""));
    check("mascara rota", try("192.168.1.50", "255.0.255.0", G, ""));
    static const char *const BAD[] = {"192.168.1", "192.168.1.256", "a.b.c.d",
        "192.168.1.5.", "192.168.1.5 ", "1.2.3.4.5", "0192.168.1.5"};
    for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); i++) {
        check(BAD[i], try(BAD[i], M, G, "") != NULL);
    }
    struct settings s;
    char json[1400];
    settings_defaults(&s);
    size_t n = settings_json(&s, json, sizeof(json));
    check("brillo medio de fabrica", s.brightness == 1);
    check("contraseña de fabrica, avisada y sin mostrar", n < sizeof(json) &&
          !strcmp(s.web_password, "12345678") && !strstr(json, "12345678") &&
          strstr(json, "\"factory_password\":true"));
    for (int i = 0; SETTING_KEYS[i]; i++) {   /* guardar y volver a leer */
        char v[SETTING_MAX];
        settings_get(&s, SETTING_KEYS[i], v);
        const char *bad = settings_set(&s, SETTING_KEYS[i], v);
        if (bad) {
            printf("%s = %s: %s\n", SETTING_KEYS[i], v, bad);
        }
        check(SETTING_KEYS[i], !bad);
    }
    printf("FALLOS: %d\n", fails);
    return fails != 0;
}
