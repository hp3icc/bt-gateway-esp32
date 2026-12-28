/* Paquetes del AMBE3000: ida y vuelta, bytes sueltos, basura y cortes.
 * gcc -Imain tests/test_dv3k.c main/dv3k.c -o /tmp/d && /tmp/d */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dv3k.h"

static int fails;
static void check(const char *what, bool ok)
{
    printf("%s  %s\n", ok ? "BIEN " : "FALLO", what);
    fails += !ok;
}

static struct dv3k p;
static int feed(const uint8_t *d, size_t n, size_t *last)
{
    int got = 0;
    for (size_t i = 0; i < n; i++) {
        size_t len = dv3k_byte(&p, d[i]);
        if (len) {
            got++;
            *last = len;
        }
    }
    return got;
}

int main(void)
{
    uint8_t a[DV3K_MAX], b[DV3K_MAX], ambe[9], back[9];
    int16_t pcm[DV3K_SAMPLES], out[DV3K_SAMPLES];
    size_t len = 0, n, m;

    for (int i = 0; i < DV3K_SAMPLES; i++) {
        pcm[i] = i * 409 - 32768;
    }
    for (int i = 0; i < 9; i++) {
        ambe[i] = 0x61;                   /* parece un comienzo */
    }
    n = dv3k_speech(a, pcm);
    static const uint8_t head[] = {0x61, 0x01, 0x42, 0x02, 0x00, 0xA0, 0x80, 0};
    check("voz: cabecera y orden de bytes", n == 326 && !memcmp(a, head, 8));
    check("voz: ida y vuelta", feed(a, n, &len) == 1 && len == n &&
          dv3k_get_speech(p.buf, len, out) && !memcmp(pcm, out, sizeof(pcm)));
    check("voz no se toma por trama", !dv3k_get_channel(p.buf, len, back));

    m = dv3k_channel(b, ambe);
    static const uint8_t chan[] = {0x61, 0x00, 0x0B, 0x01, 0x01, 0x48};
    check("trama: cabecera", m == 15 && !memcmp(b, chan, 6));
    check("trama: ida y vuelta", feed(b, m, &len) == 1 &&
          dv3k_get_channel(p.buf, len, back) && !memcmp(ambe, back, 9));

    static const uint8_t noise[] = {0xFF, 0x00, 0x61, 0xFF, 0xFF, 0x61, 0x00};
    feed(noise, sizeof(noise), &len);
    /* la basura acaba como un comienzo creible: se traga lo que anuncia */
    memset(ambe, 0x5A, 9);
    dv3k_channel(b, ambe);
    int tries = 1;
    while (tries < 100 && !(feed(b, m, &len) == 1 &&
                            dv3k_get_channel(p.buf, len, back) &&
                            !memcmp(ambe, back, 9))) {
        tries++;
    }
    printf("       se recupera en el paquete %d\n", tries);
    check("tras basura vuelve a entender", tries <= 25);

    memset(&p, 0, sizeof(p));
    feed(a, 100, &len);                   /* un paquete a medias */
    int got = 0;
    for (int i = 0; i < 40; i++) {
        got += feed(b, m, &len);
    }
    check("tras un paquete cortado se recupera", got >= 20);

    srand(1);
    for (int i = 0; i < 3000000; i++) {
        size_t l = dv3k_byte(&p, rand() % 4 ? rand() : 0x61);
        if (l) {
            dv3k_get_speech(p.buf, l, out);
            dv3k_get_channel(p.buf, l, back);
        }
    }
    check("tres millones de bytes al azar, sin salirse", p.n <= DV3K_MAX);
    printf("FALLOS: %d\n", fails);
    return fails != 0;
}
