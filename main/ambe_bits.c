#include "ambe_bits.h"

#include <string.h>

#include "bits.h"

const uint8_t AMBE_SILENCE[9] = {0xB9, 0xE8, 0x81, 0x52, 0x61,
                                 0x73, 0x00, 0x2A, 0x6B};

uint32_t golay24(uint32_t value)
{
    uint32_t c = value << 11;
    for (int i = 22; i > 10; i--) {
        if (c >> i & 1) {
            c ^= 0xC75u << (i - 11);
        }
    }
    uint32_t word = value << 11 | c;
    return word << 1 | (__builtin_popcount(word) & 1);
}

int golay24_fix(uint32_t word)
{
    if (golay24(word >> 12) == word) {
        return word >> 12;
    }
    for (int v = 0; v < 4096; v++) {
        if (__builtin_popcount(golay24(v) ^ word) <= 3) {
            return v;
        }
    }
    return -1;
}

/* Entrelazado de DMR: de cada pareja de bits, palabra y posicion de cada uno */
static const uint8_t rW[36] = {0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,
                               0,1,0,1,0,2,0,2,0,2,0,2,0,2,0,2,0,2};
static const uint8_t rX[36] = {23,10,22,9,21,8,20,7,19,6,18,5,17,4,16,3,15,2,
                               14,1,13,0,12,10,11,9,10,8,9,7,8,6,7,5,6,4};
static const uint8_t rY[36] = {0,2,0,2,0,2,0,2,0,3,0,3,1,3,1,3,1,3,
                               1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3};
static const uint8_t rZ[36] = {5,3,4,2,3,1,2,0,1,13,0,12,22,11,21,10,20,9,
                               19,8,18,7,17,6,16,5,15,4,14,3,13,2,12,1,11,0};

/* La segunda palabra va blanqueada segun la primera */
static uint32_t whitening(uint32_t first)
{
    uint32_t p = 16 * first, out = 0;
    for (int i = 0; i < 23; i++) {
        p = (173 * p + 13849) & 0xFFFF;
        out = out << 1 | p >> 15;
    }
    return out;
}

void ambe_to_49(const uint8_t *in, uint8_t *bits)
{
    uint32_t w[4] = {0};
    for (int i = 0; i < 36; i++) {
        uint32_t pair = in[i / 4] >> (6 - 2 * (i % 4));
        w[rW[i]] |= (pair >> 1 & 1) << rX[i];
        w[rY[i]] |= (pair & 1) << rZ[i];
    }
    int fixed = golay24_fix(w[0]);
    uint32_t first = fixed < 0 ? w[0] >> 12 : (uint32_t)fixed;
    uint32_t second = w[1] ^ whitening(first);
    /* le falta la paridad: se le pone la que toque */
    fixed = golay24_fix(second << 1 | (__builtin_popcount(second) & 1));
    bits_put(bits, first, 12);
    bits_put(bits + 12, fixed < 0 ? second >> 11 : (uint32_t)fixed, 12);
    bits_put(bits + 24, w[2], 11);
    bits_put(bits + 35, w[3], 14);
}

void ambe_from_49(const uint8_t *bits, uint8_t *out)
{
    uint32_t first = bits_get(bits, 12);
    uint32_t w[4] = {golay24(first),
                     golay24(bits_get(bits + 12, 12)) >> 1 ^ whitening(first),
                     bits_get(bits + 24, 11), bits_get(bits + 35, 14)};
    memset(out, 0, 9);
    for (int i = 0; i < 36; i++) {
        uint32_t pair = (w[rW[i]] >> rX[i] & 1) << 1 | (w[rY[i]] >> rZ[i] & 1);
        out[i / 4] |= pair << (6 - 2 * (i % 4));
    }
}
