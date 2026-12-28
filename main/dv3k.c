#include "dv3k.h"

#include <string.h>

#define START 0x61

/* La paridad viene activada: este paquete la lleva y la quita */
const uint8_t DV3K_NO_PARITY[8] = {START, 0, 4, DV3K_CONTROL,
                                   0x3F, 0, 0x2F, 0x14};
/* AMBE+2 de 2450 bps mas 1150 de correccion: DMR */
const uint8_t DV3K_RATE_DMR[13] = {0x0A, 0x04, 0x31, 0x07, 0x54, 0x24, 0,
                                   0,    0,    0,    0,    0x6F, 0x48};

static size_t header(uint8_t *out, size_t n, uint8_t type)
{
    out[0] = START;
    out[1] = n >> 8;
    out[2] = n;
    out[3] = type;
    return n + 4;
}

size_t dv3k_control(uint8_t *out, const uint8_t *fields, size_t n)
{
    memcpy(out + 4, fields, n);
    return header(out, n, DV3K_CONTROL);
}

size_t dv3k_speech(uint8_t *out, const int16_t *pcm)
{
    out[4] = 0x00;
    out[5] = DV3K_SAMPLES;
    for (int i = 0; i < DV3K_SAMPLES; i++) {
        out[6 + 2 * i] = (uint16_t)pcm[i] >> 8;
        out[7 + 2 * i] = pcm[i];
    }
    return header(out, 2 + 2 * DV3K_SAMPLES, DV3K_SPEECH);
}

size_t dv3k_channel(uint8_t *out, const uint8_t *ambe)
{
    out[4] = 0x01;
    out[5] = 8 * DV3K_BYTES;
    memcpy(out + 6, ambe, DV3K_BYTES);
    return header(out, 2 + DV3K_BYTES, DV3K_CHANNEL);
}

size_t dv3k_byte(struct dv3k *d, uint8_t b)
{
    size_t have = d->n;
    if (have >= 4 && have == 4u + (d->buf[1] << 8 | d->buf[2])) {
        have = 0;                         /* el anterior ya se entrego */
    }
    d->buf[have++] = b;
    /* fuera de sincronia: se busca el siguiente comienzo creible */
    while (have && (d->buf[0] != START ||
                    (have >= 3 && (d->buf[1] << 8 | d->buf[2]) + 4 > DV3K_MAX) ||
                    (have >= 3 && !(d->buf[1] | d->buf[2])) ||
                    (have >= 4 && d->buf[3] > DV3K_SPEECH))) {
        memmove(d->buf, d->buf + 1, --have);
    }
    d->n = have;
    return have >= 4 && have == 4u + (d->buf[1] << 8 | d->buf[2]) ? have : 0;
}

/* Salta el campo opcional de canal y comprueba el que se busca */
static const uint8_t *field(const uint8_t *pkt, size_t n, uint8_t type,
                            uint8_t id, uint8_t count, size_t bytes)
{
    const uint8_t *p = pkt + 4;
    if (n < 5 || pkt[3] != type) {
        return NULL;
    }
    if (*p == 0x40) {
        p++;
    }
    if ((size_t)(pkt + n - p) < 2 + bytes || p[0] != id || p[1] != count) {
        return NULL;
    }
    return p + 2;
}

bool dv3k_get_speech(const uint8_t *pkt, size_t n, int16_t *pcm)
{
    const uint8_t *p = field(pkt, n, DV3K_SPEECH, 0x00, DV3K_SAMPLES,
                             2 * DV3K_SAMPLES);
    for (int i = 0; p && i < DV3K_SAMPLES; i++) {
        pcm[i] = p[2 * i] << 8 | p[2 * i + 1];
    }
    return p;
}

bool dv3k_get_channel(const uint8_t *pkt, size_t n, uint8_t *ambe)
{
    const uint8_t *p = field(pkt, n, DV3K_CHANNEL, 0x01, 8 * DV3K_BYTES,
                             DV3K_BYTES);
    if (p) {
        memcpy(ambe, p, DV3K_BYTES);
    }
    return p;
}
