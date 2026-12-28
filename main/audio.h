/* Audio a 8 kHz, 16 bits, mono: lo que usa el codec AMBE. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RATE 8000
#define FRAME 160                 /* 20 ms */
#define NO_LEVEL (-99.0f)

float audio_dbfs(const int16_t *x, size_t n);

/* grabacion compacta: un byte por muestra */
uint8_t ulaw_encode(int16_t v);
int16_t ulaw_decode(uint8_t u);

/* 16 kHz <-> 8 kHz, para la voz Bluetooth de banda ancha */
#define HALF_TAPS 63
struct half {
    int16_t z[HALF_TAPS];
};
size_t half_down(struct half *h, const int16_t *in, size_t n, int16_t *out);
size_t half_up(struct half *h, const int16_t *in, size_t n, int16_t *out);

/* musica estereo de cualquier frecuencia -> 8 kHz mono, por promedio */
struct mix {
    uint32_t phase;
    int32_t sum, count;
};
size_t mix_down(struct mix *m, const int16_t *in, size_t pairs, uint32_t rate,
                int16_t *out, size_t max);

/* pitidos de prueba: medio segundo si, medio no */
struct beep {
    uint32_t n;
};
void beep_fill(struct beep *b, int16_t *out, size_t n, uint32_t rate);

/* detector de voz por tramas de 20 ms */
struct vox {
    float threshold;
    int attack, hang;             /* en tramas */
    int above, below;
    bool active;
};
/* 1: empieza; -1: termina; 0: sin cambios */
int vox_push(struct vox *v, float level);
