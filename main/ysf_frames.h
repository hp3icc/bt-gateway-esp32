/* Tramas C4FM de Yaesu (YSF) y paquetes YSFD de los reflectores. Pasado a C
 * de bt-gateway. Una trama son 100 ms: sincronia (5 bytes), FICH (25) y cinco
 * bloques de 18: en DN, 5 de datos y 13 de voz. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define YSF_PACKET 155
enum { YSF_HEADER = 0, YSF_VOICE = 1, YSF_END = 2 };       /* FI */
enum { YSF_DN = 2, YSF_VW = 3 };                           /* DT */

struct ysf_call {
    char call[11], radio[6];
    uint8_t dgid, count, n;
};
void ysf_begin(struct ysf_call *c, const char *callsign, int dgid);
void ysf_header(struct ysf_call *c, uint8_t *out);
void ysf_end(struct ysf_call *c, uint8_t *out);
void ysf_voice(struct ysf_call *c, const uint8_t bits[5][49], uint8_t *out);

struct ysf_fich {
    uint8_t fi, fn, ft, dt, dgid;
};
bool ysf_read_fich(const uint8_t *frame, struct ysf_fich *f);  /* de 120 */
void ysf_read_voice(const uint8_t *frame, int block, uint8_t *bits49);
