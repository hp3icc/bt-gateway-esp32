#include "audio.h"

#include <math.h>
#include <string.h>

float audio_dbfs(const int16_t *x, size_t n)
{
    float sum = 0;
    for (size_t i = 0; i < n; i++) {
        sum += (float)x[i] * x[i];
    }
    if (n == 0 || sum == 0) {
        return NO_LEVEL;
    }
    return 10 * log10f(sum / n / (32768.0f * 32768.0f));
}

uint8_t ulaw_encode(int16_t v)
{
    int sign = v < 0 ? 0x80 : 0;
    int x = v < 0 ? -(int)v : v;
    if (x > 32635) {
        x = 32635;
    }
    x += 132;
    int exponent = 7;
    for (int mask = 0x4000; !(x & mask) && exponent > 0; mask >>= 1) {
        exponent--;
    }
    return ~(sign | exponent << 4 | (x >> (exponent + 3) & 0x0F));
}

int16_t ulaw_decode(uint8_t u)
{
    u = ~u;
    int x = (((u & 0x0F) << 3) + 132) << (u >> 4 & 7);
    return u & 0x80 ? 132 - x : x - 132;
}

/* Paso bajo de media banda (corte 4 kHz a 16 kHz), ventana de Kaiser: plano
 * hasta 3,4 kHz. Los coeficientes pares, salvo el central, son cero. */
static const int16_t HALF[HALF_TAPS] = {
    -12, 0, 26, 0, -45, 0, 72, 0, -109, 0, 156, 0,
    -218, 0, 298, 0, -400, 0, 533, 0, -710, 0, 957, 0,
    -1328, 0, 1968, 0, -3405, 0, 10409, 16384, 10409, 0, -3405, 0,
    1968, 0, -1328, 0, 957, 0, -710, 0, 533, 0, -400, 0,
    298, 0, -218, 0, 156, 0, -109, 0, 72, 0, -45, 0,
    26, 0, -12};

static int16_t clip(int32_t v)
{
    return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

static void shift(struct half *h, int16_t v)
{
    memmove(h->z, h->z + 1, sizeof(h->z) - sizeof(h->z[0]));
    h->z[HALF_TAPS - 1] = v;
}

static int16_t filter(const struct half *h, int bits)
{
    int64_t sum = 1 << (bits - 1);
    for (int i = 0; i < HALF_TAPS; i++) {
        if (HALF[i]) {
            sum += (int32_t)HALF[i] * h->z[i];
        }
    }
    return clip(sum >> bits);
}

size_t half_down(struct half *h, const int16_t *in, size_t n, int16_t *out)
{
    size_t made = 0;
    for (size_t i = 0; i + 1 < n; i += 2) {
        shift(h, in[i]);
        shift(h, in[i + 1]);
        out[made++] = filter(h, 15);
    }
    return made;
}

size_t half_up(struct half *h, const int16_t *in, size_t n, int16_t *out)
{
    for (size_t i = 0; i < n; i++) {
        shift(h, in[i]);
        out[2 * i] = filter(h, 14);       /* el doble: la mitad son ceros */
        shift(h, 0);
        out[2 * i + 1] = filter(h, 14);
    }
    return 2 * n;
}

size_t mix_down(struct mix *m, const int16_t *in, size_t pairs, uint32_t rate,
                int16_t *out, size_t max)
{
    size_t made = 0;
    for (size_t i = 0; i < pairs; i++) {
        m->sum += (in[2 * i] + in[2 * i + 1]) / 2;
        m->count++;
        m->phase += RATE;
        if (m->phase >= rate) {
            m->phase -= rate;
            if (made < max) {
                out[made++] = m->sum / m->count;
            }
            m->sum = m->count = 0;
        }
    }
    return made;
}

void beep_fill(struct beep *b, int16_t *out, size_t n, uint32_t rate)
{
    for (size_t i = 0; i < n; i++, b->n++) {
        uint32_t half_second = b->n / (rate / 2);
        /* 1 kHz: un ciclo entero cada rate/1000 muestras */
        float turn = (float)(b->n % (rate / 1000)) / (rate / 1000);
        out[i] = half_second % 2 ? 0 : 10000 * sinf(2 * (float)M_PI * turn);
    }
}

int vox_push(struct vox *v, float level)
{
    if (level >= v->threshold) {
        v->below = 0;
        if (!v->active && ++v->above >= v->attack) {
            v->active = true;
            return 1;
        }
    } else {
        v->above = 0;
        if (v->active && ++v->below >= v->hang) {
            v->active = false;
            v->below = 0;
            return -1;
        }
    }
    return 0;
}
