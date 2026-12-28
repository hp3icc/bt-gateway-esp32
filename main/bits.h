/* Bits sueltos (uno por byte), del mas alto al mas bajo. */
#pragma once
#include <stddef.h>
#include <stdint.h>

static inline void bits_put(uint8_t *out, uint64_t value, int n)
{
    for (int i = 0; i < n; i++) {
        out[i] = value >> (n - 1 - i) & 1;
    }
}

static inline uint32_t bits_get(const uint8_t *in, int n)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++) {
        v = v << 1 | in[i];
    }
    return v;
}

static inline void bits_unpack(uint8_t *out, const uint8_t *in, size_t bytes)
{
    for (size_t i = 0; i < 8 * bytes; i++) {
        out[i] = in[i / 8] >> (7 - i % 8) & 1;
    }
}

static inline void bits_pack(uint8_t *out, const uint8_t *in, size_t bytes)
{
    for (size_t i = 0; i < bytes; i++) {
        out[i] = bits_get(in + 8 * i, 8);
    }
}
