#include "dmr_frames.h"

#include <stdio.h>
#include <string.h>

#include "bits.h"

#define VOICE_SYNC 0x755FD7DF75F7ULL
#define DATA_SYNC 0xDFF57D75DF5DULL
/* codigo de color 1 */
static const uint32_t SLOT_TYPE[2] = {0x11B8C, 0x12A59};
static const uint16_t EMB[5] = {0x1391, 0x1774, 0x1774, 0x1507, 0x11E2};

/* bits de datos que suma cada bit de control, como mascaras */
#define B(i) (1u << (i))
static const uint16_t H16[5] = {
    B(0) | B(1) | B(2) | B(3) | B(5) | B(7) | B(8),
    B(1) | B(2) | B(3) | B(4) | B(6) | B(8) | B(9),
    B(2) | B(3) | B(4) | B(5) | B(7) | B(9) | B(10),
    B(0) | B(1) | B(2) | B(4) | B(6) | B(7) | B(10),
    B(0) | B(2) | B(5) | B(6) | B(8) | B(9) | B(10)};
static const uint16_t H13[4] = {
    B(0) | B(1) | B(3) | B(5) | B(6), B(0) | B(1) | B(2) | B(4) | B(6) | B(7),
    B(0) | B(1) | B(2) | B(3) | B(5) | B(7) | B(8), B(0) | B(2) | B(4) | B(5) | B(8)};

static uint8_t sum(const uint8_t *d, int step, uint16_t mask)
{
    uint8_t x = 0;
    for (int i = 0; mask; i++, mask >>= 1) {
        x ^= mask & 1 ? d[i * step] : 0;
    }
    return x;
}

static uint8_t gf_mul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    for (; b; b >>= 1) {
        r ^= b & 1 ? a : 0;
        a = a << 1 ^ (a & 0x80 ? 0x1D : 0);
    }
    return r;
}

/* LC con su Reed-Solomon (12,9) y su BPTC (196,96), entrelazado */
static void full_lc(const uint8_t *lc, uint8_t mask, uint8_t *out)
{
    uint8_t p[3] = {0}, data[12], d[99] = {0}, m[13][15];
    for (int i = 0; i < 9; i++) {
        uint8_t x = lc[i] ^ p[2];
        p[2] = p[1] ^ gf_mul(14, x);
        p[1] = p[0] ^ gf_mul(56, x);
        p[0] = gf_mul(64, x);
    }
    memcpy(data, lc, 9);
    for (int i = 0; i < 3; i++) {
        data[9 + i] = p[2 - i] ^ mask;
    }
    bits_unpack(d + 3, data, 12);
    for (int r = 0; r < 9; r++) {
        memcpy(m[r], d + 11 * r, 11);
        for (int i = 0; i < 4; i++) {
            m[r][11 + i] = sum(m[r], 1, H16[i]);
        }
    }
    for (int c = 0; c < 15; c++) {
        for (int i = 0; i < 4; i++) {
            m[9 + i][c] = sum(&m[0][c], 15, H13[i]);
        }
    }
    out[0] = 0;
    for (int i = 1; i < 196; i++) {
        out[i * 181 % 196] = m[(i - 1) / 15][(i - 1) % 15];
    }
}

static void embedded_lc(const uint8_t *lc, uint8_t part[5][32])
{
    uint8_t d[72], m[8][16] = {{0}};
    int total = 0, pos = 0;
    for (int i = 0; i < 9; i++) {
        total += lc[i];
    }
    bits_unpack(d, lc, 9);
    for (int r = 0; r < 7; r++) {
        int take = r < 2 ? 11 : 10;
        memcpy(m[r], d + pos, take);
        pos += take;
        if (r >= 2) {
            m[r][10] = total % 31 >> (6 - r) & 1;
        }
        for (int i = 0; i < 5; i++) {
            m[r][11 + i] = sum(m[r], 1, H16[i]);
        }
        for (int c = 0; c < 16; c++) {
            m[7][c] ^= m[r][c];
        }
    }
    for (int i = 0; i < 128; i++) {
        part[i / 32][i % 32] = m[i % 8][i / 8];
    }
    memset(part[4], 0, 32);
}

static void put24(uint8_t *out, uint32_t v)
{
    out[0] = v >> 16;
    out[1] = v >> 8;
    out[2] = v;
}

static void put32(uint8_t *out, uint32_t v)
{
    out[0] = v >> 24;
    put24(out + 1, v);
}

void dmr_begin(struct dmr_call *c, uint32_t src, uint32_t tg, uint32_t peer,
               int slot, uint32_t stream)
{
    uint8_t lc[9] = {0};
    memset(c, 0, sizeof(*c));
    put24(c->head, src);
    put24(c->head + 3, tg);
    put32(c->head + 6, peer);
    c->slot = slot == 2 ? 0x80 : 0;
    put32(c->stream, stream);
    put24(lc + 3, tg);
    put24(lc + 6, src);
    full_lc(lc, 0x96, c->lc[0]);
    full_lc(lc, 0x99, c->lc[1]);
    embedded_lc(lc, c->part);
}

static void packet(struct dmr_call *c, uint8_t kind, const uint8_t *load,
                   uint8_t *out)
{
    memcpy(out, "DMRD", 4);
    out[4] = c->seq++;
    memcpy(out + 5, c->head, 10);
    out[15] = c->slot | kind;
    memcpy(out + 16, c->stream, 4);
    bits_pack(out + 20, load, 33);
    out[53] = out[54] = 0;
}

void dmr_control(struct dmr_call *c, int kind, uint8_t *out)
{
    uint8_t b[264];
    const uint8_t *lc = c->lc[kind - 1];
    memcpy(b, lc, 98);
    bits_put(b + 98, SLOT_TYPE[kind - 1] >> 10, 10);
    bits_put(b + 108, DATA_SYNC, 48);
    bits_put(b + 156, SLOT_TYPE[kind - 1], 10);
    memcpy(b + 166, lc + 98, 98);
    packet(c, 0x20 | kind, b, out);
}

void dmr_voice(struct dmr_call *c, const uint8_t *ambe27, uint8_t *out)
{
    uint8_t v[216], b[264];
    int n = c->burst;
    c->burst = (n + 1) % 6;
    bits_unpack(v, ambe27, 27);
    memcpy(b, v, 108);
    if (n == 0) {
        bits_put(b + 108, VOICE_SYNC, 48);
    } else {
        bits_put(b + 108, EMB[n - 1] >> 8, 8);
        memcpy(b + 116, c->part[n - 1], 32);
        bits_put(b + 148, EMB[n - 1], 8);
    }
    memcpy(b + 156, v + 108, 108);
    packet(c, n == 0 ? 0x10 : n, b, out);
}

bool dmr_parse(const uint8_t *p, size_t n, struct dmr_rx *r)
{
    if (n < 53 || memcmp(p, "DMRD", 4)) {
        return false;
    }
    const uint8_t *v = p + 20;
    int kind = p[15] >> 4 & 3;
    r->src = p[5] << 16 | p[6] << 8 | p[7];
    r->dst = p[8] << 16 | p[9] << 8 | p[10];
    memcpy(r->stream, p + 16, 4);
    r->private_call = p[15] & 0x40;
    r->type = p[15] & 15;
    r->voice = kind < 2;
    r->control = kind == 2;
    memcpy(r->ambe, v, 13);               /* la segunda va partida */
    r->ambe[13] = (v[13] & 0xF0) | (v[19] & 0x0F);
    memcpy(r->ambe + 14, v + 20, 13);
    return true;
}

void dmr_login(uint8_t *out, uint32_t peer, const char *callsign,
               const char *location)
{
    char text[DMR_LOGIN - 8 + 1];
    snprintf(text, sizeof(text),
             "%-8.8s%09d%09d%02d%02d%8s%9s%03d%-20.20s%-19s4%-124s%-40s%-40s",
             callsign, 0, 0, 1, 1, "0.000000", "00.000000", 0, location,
             "bt-gateway", "", "20210101", "MMDVM");
    memcpy(out, "RPTC", 4);
    put32(out + 4, peer);
    memcpy(out + 8, text, DMR_LOGIN - 8);
}
