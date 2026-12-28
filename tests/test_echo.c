/* La logica del eco completa, con un telefono simulado y el reloj acelerado.
 * gcc -Itests/stubs -Imain tests/test_echo.c main/audio.c -lm -o /tmp/t && /tmp/t */
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "fakes.h"
#define getchar() (-1)
#include "../main/main.c"
#undef getchar

static int fails;
static char logs[20000];
static int64_t now;
static int clock_ms, end_ms, button;
static bool key;
static int key_down_ms, key_up_ms, opens, asked_open;
static bool app_opens = true;             /* la app abre la voz con F11 */
static bool music;                        /* la app suena por musica */
static int talk_from, talk_to;            /* cuando habla la otra estacion */
static bool abrupt;                       /* y corta sin mandar silencio */
static int16_t mic[16 * RATE];            /* lo que oye el telefono */
static int mic_n;
static jmp_buf done;
volatile struct bt_state bt;

void test_log(char level, const char *fmt, ...)
{
    char line[300];
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof(line), fmt, a);
    va_end(a);
    snprintf(logs + strlen(logs), sizeof(logs) - strlen(logs), "%c %s\n",
             level, line);
}

int64_t esp_timer_get_time(void) { return now; }
int gpio_get_level(int pin) { return pin == BUTTON ? !button : 1; }

struct stream {
    uint8_t d[8192];
    size_t n;
};
StreamBufferHandle_t xStreamBufferCreate(size_t size, size_t t)
{
    return calloc(1, sizeof(struct stream));
}
size_t xStreamBufferSend(StreamBufferHandle_t s, const void *p, size_t n, int w)
{
    n = n > sizeof(s->d) - s->n ? sizeof(s->d) - s->n : n;
    memcpy(s->d + s->n, p, n);
    s->n += n;
    return n;
}
size_t xStreamBufferReceive(StreamBufferHandle_t s, void *p, size_t n, int w)
{
    n = n > s->n ? s->n : n;
    memcpy(p, s->d, n);
    memmove(s->d, s->d + n, s->n - n);
    s->n -= n;
    return n;
}
size_t xStreamBufferBytesAvailable(StreamBufferHandle_t s) { return s->n; }

bool bt_key(bool down)
{
    if (!bt.hid) {
        return false;
    }
    if (down && !key) {
        key_down_ms = clock_ms;
    }
    if (!down && key) {
        key_up_ms = clock_ms;
    }
    key = down;
    return true;
}
void bt_open_voice(void)
{
    asked_open++;
    bt.sco = true;
}
void bt_start(const char *name) {}
void bt_tick(void) {}
void bt_forget(void) {}
void bt_report(void) {}

/* pasa el tiempo: cada milisegundo, el telefono hace lo suyo */
void vTaskDelay(int ms)
{
    while (ms--) {
        now += 1000;
        clock_ms++;
        if (clock_ms >= end_ms) {
            longjmp(done, 1);
        }
        if (key && app_opens && clock_ms - key_down_ms == 300) {
            bt.sco = true;
            opens++;
        }
        if (!key && bt.sco && clock_ms - key_up_ms == 500) {
            bt.sco = false;
        }
        bool talking = clock_ms >= talk_from && clock_ms < talk_to;
        if (clock_ms % 10 == 0 && (bt.sco || (music && (talking || !abrupt)))) {
            int16_t x[80] = {0};
            for (int i = 0; talking && i < 80; i++) {
                x[i] = 6000 * sinf(2 * (float)M_PI * 440 *
                                   (clock_ms * 8 + i) / RATE);
            }
            on_phone_audio(x, 80, bt.sco);
            if (bt.sco) {
                on_mic_needed(x, 80);
                if (key && mic_n + 80 <= (int)(sizeof(mic) / 2)) {
                    memcpy(mic + mic_n, x, sizeof(x));
                    mic_n += 80;
                }
            }
        }
    }
}

static void scene(const char *name, int seconds)
{
    printf("--- %s\n", name);
    logs[0] = 0;
    now = 1;
    clock_ms = button = mic_n = opens = asked_open = 0;
    key = false;
    end_ms = seconds * 1000;
    state = IDLE;
    source = SILENCE;
    stored = played = 0;
    memset(&vox.above, 0, sizeof(vox) - offsetof(struct vox, above));
    bt = (struct bt_state){.hfp = true, .a2dp = true, .hid = true};
    if (!setjmp(done)) {
        app_main();
    }
}

static void check(const char *what, bool ok)
{
    printf("%s  %s\n", ok ? "BIEN " : "FALLO", what);
    fails += !ok;
    if (!ok) {
        printf("%s", logs);
    }
}

/* segundos con sonido en lo que oyo el telefono */
static float sound(void)
{
    int n = 0;
    for (int i = 0; i + 160 <= mic_n; i += 160) {
        n += audio_dbfs(mic + i, 160) > -40;
    }
    return n * 0.02f;
}

static int count(const char *what)
{
    int n = 0;
    for (const char *p = logs; (p = strstr(p, what)); p++) {
        n++;
    }
    return n;
}

int main(void)
{
    talk_from = 2000;
    talk_to = 5000;
    music = true;
    scene("la app suena por musica y abre el microfono con F11", 20);
    check("vuelve la voz entera", fabsf(sound() - 3) < 0.15f);
    check("una sola vez, sin oirse a si mismo", count("F11 pulsada") == 1);
    check("suelta la tecla", !key && count("F11 suelta") == 1);
    check("no hizo falta pedir la voz", asked_open == 0 && opens == 1);

    abrupt = true;
    scene("la app corta el sonido de golpe", 20);
    check("se da cuenta y contesta", fabsf(sound() - 3) < 0.15f);
    abrupt = false;

    talk_to = 30000;
    scene("alguien habla 28 segundos seguidos", 26);
    check("graba lo que cabe y no se queda atascado",
          count("7.0 s grabados") == 1 && fabsf(sound() - 7) < 0.15f &&
              count("F11 suelta") == 1 && count("FALTA DE TIEMPO") == 0);
    talk_to = 5000;

    app_opens = false;
    scene("la app no abre el microfono", 20);
    check("lo pide y contesta", asked_open == 1 && fabsf(sound() - 3) < 0.15f);
    app_opens = true;

    talk_from = talk_to = 0;
    scene("boton BOOT", 1);
    button = 0;
    printf("--- boton BOOT pulsado\n");
    logs[0] = 0;
    clock_ms = mic_n = 0;
    end_ms = 5000;
    state = IDLE;
    bt = (struct bt_state){.hfp = true, .hid = true};
    if (!setjmp(done)) {
        button = 1;
        app_main();
    }
    check("transmite pitidos mientras se pulsa",
          key && count("enviando pitidos") == 1 && sound() > 1.5f &&
              sound() < 2.7f);

    talk_from = 2000;
    talk_to = 5000;
    printf("FALLOS: %d\n", fails);
    return fails != 0;
}
