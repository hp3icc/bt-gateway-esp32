/* gcc -Imain tests/test_audio.c main/audio.c -lm -o /tmp/t && /tmp/t */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"

static int fails;
#define CHECK(cond, ...)                                                      \
    do {                                                                      \
        int ok = (cond);                                                      \
        fails += !ok;                                                         \
        printf("%s  ", ok ? "BIEN " : "FALLO");                               \
        printf(__VA_ARGS__);                                                  \
        printf("\n");                                                         \
    } while (0)

static void tone(int16_t *x, int n, float f, float rate, float amp)
{
    for (int i = 0; i < n; i++) {
        x[i] = lrintf(amp * sinf(2 * (float)M_PI * f * i / rate));
    }
}

int main(void)
{
    static int16_t x[16000], y[32000];

    tone(x, 8000, 1000, 8000, 32767);
    CHECK(fabsf(audio_dbfs(x, 8000) + 3.01f) < 0.1f, "nivel de un tono a tope");
    memset(y, 0, sizeof(y));
    CHECK(audio_dbfs(y, 160) == NO_LEVEL, "silencio");

    float worst = 0;
    for (int v = -32768; v < 32768; v++) {
        int d = ulaw_decode(ulaw_encode(v));
        float e = abs(d - v) / (float)(abs(v) + 132);
        worst = e > worst ? e : worst;
    }
    CHECK(worst < 0.035f, "grabacion: error maximo %.1f %%", 100 * worst);

    for (int f = 300; f <= 3000; f += 900) {
        struct half h = {0};
        tone(x, 16000, f, 16000, 8000);
        size_t n = half_down(&h, x, 16000, y);
        float g = audio_dbfs(y + 500, n - 500) - audio_dbfs(x, 16000);
        CHECK(n == 8000 && fabsf(g) < 0.5f, "bajar a 8 kHz, %d Hz: %.2f dB", f, g);
    }
    struct half h = {0};
    tone(x, 16000, 5500, 16000, 8000);
    size_t n = half_down(&h, x, 16000, y);
    CHECK(audio_dbfs(y + 500, n - 500) - audio_dbfs(x, 16000) < -40,
          "bajar a 8 kHz quita lo que no cabe: %.0f dB",
          audio_dbfs(y + 500, n - 500) - audio_dbfs(x, 16000));

    memset(&h, 0, sizeof(h));
    tone(x, 8000, 1000, 8000, 8000);
    n = half_up(&h, x, 8000, y);
    static int16_t ideal[16000];
    tone(ideal, 16000, 1000, 16000, 8000);
    float best = 0;
    for (int lag = 0; lag < 32; lag++) {      /* igual que el ideal, retrasado */
        double e = 0, s = 0;
        for (int i = 1000; i < 15000; i++) {
            e += pow(y[i + lag] - ideal[i], 2);
            s += pow(ideal[i], 2);
        }
        float sdr = 10 * log10(s / (e + 1));
        best = sdr > best ? sdr : best;
    }
    CHECK(n == 16000 && best > 40, "subir a 16 kHz: limpio a %.0f dB", best);

    uint32_t rates[] = {16000, 32000, 44100, 48000};
    for (int r = 0; r < 4; r++) {
        struct mix m = {0};
        static int16_t st[96000];
        for (uint32_t i = 0; i < rates[r]; i++) {
            st[2 * i] = st[2 * i + 1] =
                lrintf(8000 * sinf(2 * (float)M_PI * 1000 * i / rates[r]));
        }
        size_t made = 0;
        for (uint32_t i = 0; i < rates[r]; i += 512) {
            uint32_t part = rates[r] - i < 512 ? rates[r] - i : 512;
            made += mix_down(&m, st + 2 * i, part, rates[r], y + made, 512);
        }
        CHECK(made == 8000 && fabsf(audio_dbfs(y, made) + 15.26f) < 0.5f,
              "musica a %u: %zu muestras por segundo, %.1f dBFS",
              (unsigned)rates[r], made, audio_dbfs(y, made));
    }

    struct beep b = {0};
    beep_fill(&b, y, 8000, 8000);
    CHECK(audio_dbfs(y, 4000) > -14 && audio_dbfs(y + 4000, 4000) == NO_LEVEL,
          "pitidos: medio segundo si, medio no");

    struct vox v = {.threshold = -40, .attack = 3, .hang = 30};
    int begun = -1, ended = -1;
    for (int i = 0; i < 100; i++) {
        /* un golpe suelto, y voz con una pausa corta en medio */
        float level = i == 2 || (i >= 10 && i < 30) || (i >= 40 && i < 50)
                          ? -20 : -70;
        int c = vox_push(&v, level);
        begun = c == 1 && begun < 0 ? i : begun;
        ended = c == -1 && ended < 0 ? i : ended;
    }
    CHECK(begun == 12 && ended == 79, "voz: empieza en %d y termina en %d",
          begun, ended);

    printf("FALLOS: %d\n", fails);
    return fails != 0;
}
