/* Tramas DMR e YSF: deben ser identicas, bit a bit, a las de bt-gateway, que
 * a su vez se compararon con adn-player y MMDVM_CM. Los vectores salen de
 * tests/vectores.py, con el codigo de bt-gateway y mbelib-neo.
 * gcc -Imain tests/test_frames.c main/dmr_frames.c main/ysf_frames.c \
 *     main/ambe_bits.c -o /tmp/f && /tmp/f tests/vectores.txt */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ambe_bits.h"
#include "bits.h"
#include "dmr_frames.h"
#include "ysf_frames.h"

static int fails, checks;
static void check(const char *what, bool ok)
{
    checks++;
    if (!ok) {
        printf("FALLO  %s\n", what);
        fails++;
    }
}

static size_t hex(const char *s, uint8_t *out)
{
    size_t n = 0;
    unsigned v;
    while (sscanf(s + 2 * n, "%2x", &v) == 1) {
        out[n++] = v;
    }
    return n;
}

int main(int argc, char **argv)
{
    static char line[2000], kind[20], a[900], b[900];
    uint8_t x[400], y[400], out[400];
    struct dmr_call dmr;
    struct ysf_call ysf;
    FILE *f = fopen(argv[1], "r");
    int ndmr = 0, nysf = 0, nvoice = 0;
    while (f && fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%19s %899s %899s", kind, a, b) < 2) {
            continue;
        }
        if (!strcmp(kind, "ambe")) {      /* 49 bits en 7 bytes, y sus 9 */
            uint8_t bits[56], back[49], nine[9];
            hex(a, x);
            hex(b, y);
            bits_unpack(bits, x, 7);
            ambe_from_49(bits, nine);
            check("49 a 72 bits", !memcmp(nine, y, 9));
            ambe_to_49(y, back);
            check("72 a 49 bits", !memcmp(back, bits, 49));
            y[0] ^= 0x80;                 /* tres errores en la primera */
            y[1] ^= 0x80;
            y[2] ^= 0x80;
            ambe_to_49(y, back);
            check("72 a 49 bits con errores", !memcmp(back, bits, 49));
            nvoice++;
        } else if (!strcmp(kind, "dmr")) {
            unsigned src, tg, peer, slot, stream;
            sscanf(a, "%u,%u,%u,%u,%u", &src, &tg, &peer, &slot, &stream);
            dmr_begin(&dmr, src, tg, peer, slot, stream);
        } else if (!strcmp(kind, "dmrc") || !strcmp(kind, "dmrv")) {
            hex(b, y);
            if (kind[3] == 'c') {
                dmr_control(&dmr, atoi(a), out);
            } else {
                struct dmr_rx r;
                hex(a, x);
                dmr_voice(&dmr, x, out);
                check("DMR: se lee la voz", dmr_parse(y, 55, &r) && r.voice &&
                      !memcmp(r.ambe, x, 27));
            }
            check("DMR: paquete", !memcmp(out, y, DMR_PACKET));
            ndmr++;
        } else if (!strcmp(kind, "login")) {
            hex(a, y);
            dmr_login(out, 714000177, "HP3ICC", "BT-Gateway TG71442");
            check("DMR: datos de la estacion", !memcmp(out, y, DMR_LOGIN));
        } else if (!strcmp(kind, "ysf")) {
            ysf_begin(&ysf, a, atoi(b));
        } else if (!strcmp(kind, "ysfh") || !strcmp(kind, "ysfe") ||
                   !strcmp(kind, "ysfv")) {
            struct ysf_fich fich = {0};
            uint8_t bits[5][49];
            int fi = kind[3] == 'h' ? 0 : kind[3] == 'v' ? 1 : 2;
            hex(kind[3] == 'v' ? b : a, y);
            if (fi == 1) {
                hex(a, x);
                for (int i = 0; i < 5; i++) {
                    uint8_t t[56], back[49];
                    bits_unpack(t, x + 7 * i, 7);
                    memcpy(bits[i], t, 49);
                    ysf_read_voice(y + 35, i, back);
                    check("YSF: se lee la voz", !memcmp(back, bits[i], 49));
                }
                ysf_voice(&ysf, bits, out);
            } else if (fi == 0) {
                ysf_header(&ysf, out);
            } else {
                ysf_end(&ysf, out);
            }
            check("YSF: paquete", !memcmp(out, y, YSF_PACKET));
            for (int i = 0; i < 6; i++) {     /* con seis bits malos */
                y[40 + i * 4] ^= 1 << i;
            }
            check("YSF: FICH danado", ysf_read_fich(y + 35, &fich) &&
                  fich.fi == fi && fich.dt == YSF_DN && fich.dgid == ysf.dgid);
            nysf++;
        }
    }
    int fooled = 0;                       /* ruido: no debe creerselo */
    struct ysf_fich fich;
    srand(1);
    for (int i = 0; i < 300; i++) {
        for (int k = 0; k < 120; k++) {
            y[k] = rand();
        }
        fooled += ysf_read_fich(y, &fich);
    }
    check("YSF: el ruido no pasa por FICH", fooled == 0);
    check("hay vectores", ndmr > 20 && nysf > 20 && nvoice > 50);
    printf("%d comprobaciones (%d DMR, %d YSF, %d voces). FALLOS: %d\n",
           checks, ndmr, nysf, nvoice, fails);
    return fails != 0;
}
