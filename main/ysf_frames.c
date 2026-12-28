#include "ysf_frames.h"

#include <stdio.h>
#include <string.h>

#include "ambe_bits.h"
#include "bits.h"

#define LAST_FN 6
static const uint8_t SYNC[5] = {0xD4, 0x71, 0xC9, 0x63, 0x4D};

/* secuencia que blanquea datos y voz (x^9 + x^4 + 1) */
static const uint8_t *pn(void)
{
    static uint8_t s[160] = {1, 0, 0, 1, 0, 0, 1, 1, 1};
    static bool ready;
    if (!ready) {
        for (int i = 9; i < 160; i++) {
            s[i] = s[i - 9] ^ s[i - 5];
        }
        ready = true;
    }
    return s;
}

static uint16_t crc(const uint8_t *d, int n)
{
    uint16_t c = 0;
    while (n--) {
        c ^= *d++ << 8;
        for (int i = 0; i < 8; i++) {
            c = c << 1 ^ (c & 0x8000 ? 0x1021 : 0);
        }
    }
    return c ^ 0xFFFF;
}

/* Convolucion (K=5, tasa 1/2) y entrelazado de parejas; n bits -> n/4 bytes */
static void protect(const uint8_t *b, int n, int columns, uint8_t *out)
{
    uint8_t s = 0, spread[360];           /* s: s1 s2 s3 s4 */
    for (int i = 0; i < n; i++) {
        int at = i % columns * 40 + i / columns * 2;
        uint8_t s1 = s >> 3, s2 = s >> 2 & 1, s3 = s >> 1 & 1, s4 = s & 1;
        spread[at] = b[i] ^ s3 ^ s4;
        spread[at + 1] = b[i] ^ s1 ^ s2 ^ s4;
        s = b[i] << 3 | s >> 1;
    }
    bits_pack(out, spread, n / 4);
}

/* Viterbi del FICH: 100 parejas */
static void recover(const uint8_t *in, uint8_t *b)
{
    enum { N = 100, FAR = 10000 };
    uint8_t r[200];
    uint16_t cost[16], next[16], from[N];     /* un bit por estado */
    bits_unpack(r, in, 25);
    for (int s = 0; s < 16; s++) {
        cost[s] = s ? FAR : 0;
    }
    for (int i = 0; i < N; i++) {
        int at = i % 5 * 40 + i / 5 * 2;
        from[i] = 0;
        for (int t = 0; t < 16; t++) {        /* se llega desde dos estados */
            int d = t >> 3, best = FAR * 2;
            for (int k = 0; k < 2; k++) {
                int s = (t & 7) << 1 | k;
                int s1 = s >> 3, s2 = s >> 2 & 1, s3 = s >> 1 & 1, s4 = s & 1;
                int c = cost[s] + (d ^ s3 ^ s4 ^ r[at]) +
                        (d ^ s1 ^ s2 ^ s4 ^ r[at + 1]);
                if (c < best) {
                    best = c;
                    from[i] = (from[i] & ~(1 << t)) | k << t;
                }
            }
            next[t] = best;
        }
        memcpy(cost, next, sizeof(cost));
    }
    for (int i = N - 1, s = 0; i >= 0; i--) {  /* la cola acaba en 0 */
        b[i] = s >> 3;
        s = (s & 7) << 1 | (from[i] >> s & 1);
    }
}

static void write_fich(uint8_t *out, int fi, int fn, int dgid)
{
    /* grupo, indicativo de radio, sin squelch de codigo; SQ lleva el DG-ID */
    uint8_t f[6] = {fi << 6 | 2 << 4, fn << 3 | LAST_FN, YSF_DN, dgid & 0x7F};
    uint8_t raw[48], b[100] = {0};
    uint16_t c = crc(f, 4);
    f[4] = c >> 8;
    f[5] = c;
    bits_unpack(raw, f, 6);
    for (int i = 0; i < 4; i++) {
        bits_put(b + 24 * i, golay24(bits_get(raw + 12 * i, 12)), 24);
    }
    protect(b, 100, 5, out);
}

bool ysf_read_fich(const uint8_t *frame, struct ysf_fich *f)
{
    uint8_t b[100], raw[48], d[6];
    recover(frame + 5, b);
    for (int i = 0; i < 4; i++) {
        int v = golay24_fix(bits_get(b + 24 * i, 24));
        if (v < 0) {
            return false;
        }
        bits_put(raw + 12 * i, v, 12);
    }
    bits_pack(d, raw, 6);
    if (crc(d, 4) != (d[4] << 8 | d[5])) {
        return false;
    }
    f->fi = d[0] >> 6;
    f->fn = d[1] >> 3 & 7;
    f->ft = d[1] & 7;
    f->dt = d[2] & 3;
    f->dgid = d[3] & 0x7F;
    return true;
}

/* datos de 10 o 20 bytes -> 25 o 45 */
static void write_data(const uint8_t *data, int n, int columns, uint8_t *out)
{
    uint8_t white[22], b[180] = {0};
    bits_pack(white, pn(), n);
    for (int i = 0; i < n; i++) {
        white[i] ^= data[i];
    }
    uint16_t c = crc(white, n);
    white[n] = c >> 8;
    white[n + 1] = c;
    bits_unpack(b, white, n + 2);
    protect(b, 8 * (n + 2) + 4, columns, out);
}

static void write_voice(const uint8_t *v, uint8_t *out)
{
    uint8_t b[104], mixed[104];
    for (int i = 0; i < 81; i++) {        /* los primeros 27, por triplicado */
        b[i] = v[i / 3];
    }
    memcpy(b + 81, v + 27, 22);
    b[103] = 0;
    for (int i = 0; i < 104; i++) {
        int from = i % 4 * 26 + i / 4;
        mixed[i] = b[from] ^ pn()[from];
    }
    bits_pack(out, mixed, 13);
}

void ysf_read_voice(const uint8_t *frame, int block, uint8_t *v)
{
    uint8_t r[104], b[104];
    bits_unpack(r, frame + 30 + 18 * block + 5, 13);
    for (int i = 0; i < 104; i++) {
        int to = i % 4 * 26 + i / 4;
        b[to] = r[i] ^ pn()[to];
    }
    for (int i = 0; i < 27; i++) {
        v[i] = b[3 * i] + b[3 * i + 1] + b[3 * i + 2] > 1;
    }
    memcpy(v + 27, b + 81, 22);
}

void ysf_begin(struct ysf_call *c, const char *callsign, int dgid)
{
    memset(c, 0, sizeof(*c));
    snprintf(c->call, sizeof(c->call), "%-10.10s", callsign);
    snprintf(c->radio, sizeof(c->radio), "%-5.5s", "bt-gw");
    c->dgid = dgid;
}

static uint8_t *packet(struct ysf_call *c, uint8_t *out, bool last)
{
    memcpy(out, "YSFD", 4);
    memcpy(out + 4, c->call, 10);
    memcpy(out + 14, c->call, 10);
    memcpy(out + 24, "ALL       ", 10);
    out[34] = (c->count++ & 0x7F) << 1 | last;
    memcpy(out + 35, SYNC, 5);
    return out + 40;
}

static void blank(struct ysf_call *c, int fi, uint8_t *out)
{
    uint8_t text[20], first[45], second[45];
    uint8_t *p = packet(c, out, fi == YSF_END);
    write_fich(p, fi, 0, c->dgid);
    memset(text, '*', 5);
    memcpy(text + 5, c->radio, 5);
    memcpy(text + 10, c->call, 10);
    write_data(text, 20, 9, first);
    memset(text, ' ', 20);
    write_data(text, 20, 9, second);
    for (int i = 0; i < 5; i++) {
        memcpy(p + 25 + 18 * i, first + 9 * i, 9);
        memcpy(p + 34 + 18 * i, second + 9 * i, 9);
    }
}

void ysf_header(struct ysf_call *c, uint8_t *out)
{
    blank(c, YSF_HEADER, out);
}

void ysf_end(struct ysf_call *c, uint8_t *out)
{
    blank(c, YSF_END, out);
}

void ysf_voice(struct ysf_call *c, const uint8_t bits[5][49], uint8_t *out)
{
    static const uint8_t NOWHERE[10] = {1, 34, 97, 95, 43, 3, 17};
    uint8_t text[10], data[25];
    int fn = c->n;
    uint8_t *p = packet(c, out, false);
    c->n = (fn + 1) % (LAST_FN + 1);
    write_fich(p, YSF_VOICE, fn, c->dgid);
    memset(text, ' ', sizeof(text));
    if (fn == 0 || fn == 5) {
        memset(text, fn ? ' ' : '*', 5);
        memcpy(text + 5, c->radio, 5);
    } else if (fn == 1 || fn == 2) {
        memcpy(text, c->call, 10);
    } else if (fn == 6) {                 /* sin posicion GPS */
        memcpy(text, NOWHERE, 10);
    }
    write_data(text, 10, 5, data);
    for (int i = 0; i < 5; i++) {
        memcpy(p + 25 + 18 * i, data + 5 * i, 5);
        write_voice(bits[i], p + 30 + 18 * i);
    }
}
