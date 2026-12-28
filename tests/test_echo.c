/* La logica del eco completa, con un telefono simulado y el reloj acelerado.
 *
 * DevKit: gcc -Itests/stubs -Imain tests/test_echo.c main/audio.c -lm -o /tmp/t
 * ZUM: lo mismo con -DCONFIG_BOARD_ZUM=1, y un AMBEServer (UDP) en el puerto
 * 2460 de este equipo, por ejemplo el de emu-ambe-neo: ambeserver -s 2460 */
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "fakes.h"
#define getchar() (-1)
#include "../main/main.c"
#undef getchar
#define TAG VOICE_TAG
#if CONFIG_BOARD_ZUM
#include <arpa/inet.h>
#include <unistd.h>

#include "../main/dv3k.c"
#undef START
#define lost chip_lost
#include "../main/voice_ambe.c"
#undef lost
#else
#include "../main/voice_pcm.c"
#endif
#undef TAG

static int fails;
static char logs[20000];
static int64_t now;
static int clock_ms, end_ms, button, button_at;
static bool key;
static int key_down_ms, key_up_ms, opens, asked_open;
static bool app_opens = true;             /* la app abre la voz con F11 */
static bool music;                        /* la app suena por musica */
static int talk_from, talk_to;            /* cuando habla la otra estacion */
static bool abrupt;                       /* y corta sin mandar silencio */
static int16_t mic[32 * RATE];            /* lo que oye el telefono */
static int mic_n;
static jmp_buf done;
#if CONFIG_BOARD_ZUM
static int mute_from, mute_to;            /* cuando el chip no contesta */
#endif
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
    size_t n, size;                       /* lo que cabe, como en la placa */
};
StreamBufferHandle_t xStreamBufferCreate(size_t size, size_t t)
{
    StreamBufferHandle_t s = calloc(1, sizeof(struct stream));
    assert(size <= sizeof(s->d));
    s->size = size;
    return s;
}
size_t xStreamBufferSend(StreamBufferHandle_t s, const void *p, size_t n, int w)
{
    n = n > s->size - s->n ? s->size - s->n : n;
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
void xStreamBufferReset(StreamBufferHandle_t s) { s->n = 0; }

#if CONFIG_BOARD_ZUM
void net_start(void) {}
bool net_up(void) { return true; }
void net_status(void) {}

/* El chip: contesta el AMBEServer, con los tiempos del puerto serie y suyos */
static struct {
    uint8_t d[DV3K_MAX];
    size_t n;
    int at;
} replies[8];
static int first, count_r, busy_until, chip_ms = 3;

int uart_write_bytes(int port, const void *data, size_t n)
{
    static int s = -1;
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(2460),
                             .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    struct timeval limit = {.tv_sec = 1};
    if (s < 0) {
        s = socket(AF_INET, SOCK_DGRAM, 0);
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
    }
    if (clock_ms >= mute_from && clock_ms < mute_to) {
        return n;
    }
    assert(count_r < 8);
    sendto(s, data, n, 0, (struct sockaddr *)&to, sizeof(to));
    ssize_t got_n = recv(s, replies[(first + count_r) % 8].d, DV3K_MAX, 0);
    if (got_n > 0) {
        int begin = busy_until > clock_ms ? busy_until : clock_ms;
        /* medido en la placa: unos 15 ms al codificar y 10 al decodificar,
         * contando el puerto serie */
        busy_until = begin + n / 46 + chip_ms;
        replies[(first + count_r) % 8].n = got_n;
        replies[(first + count_r) % 8].at = busy_until + got_n / 46;
        count_r++;
    }
    return n;
}

int uart_read_bytes(int port, void *data, size_t n, int wait)
{
    if (!count_r || replies[first].at > clock_ms) {
        return 0;
    }
    n = n > replies[first].n ? replies[first].n : n;
    memcpy(data, replies[first].d, n);
    memmove(replies[first].d, replies[first].d + n, replies[first].n - n);
    replies[first].n -= n;
    if (!replies[first].n) {
        first = (first + 1) % 8;
        count_r--;
    }
    return n;
}
#endif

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
void bt_listening(bool begin) {}

/* pasa el tiempo: cada milisegundo, el telefono hace lo suyo */
void vTaskDelay(int ms)
{
    while (ms--) {
        now += 1000;
        clock_ms++;
        button = button_at && clock_ms >= button_at;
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
        }
        /* mSBC: 60 muestras cada 7,5 ms */
        if (bt.sco && (clock_ms % 15 == 0 || clock_ms % 15 == 7)) {
            int16_t x[60];
            on_mic_needed(x, 60);
            if (key && mic_n + 60 <= (int)(sizeof(mic) / 2)) {
                memcpy(mic + mic_n, x, sizeof(x));
                mic_n += 60;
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
#if CONFIG_BOARD_ZUM
    first = count_r = busy_until = 0;
#endif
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

#if CONFIG_BOARD_ZUM
#define FULL 30.0f
#else
#define FULL 7.0f
#endif

int main(void)
{
    char want[32];
    talk_from = 5000;
    talk_to = 8000;
    music = true;
    scene("la app suena por musica y abre el microfono con F11", 24);
    check("vuelve la voz entera", fabsf(sound() - 3) < 0.15f);
    check("sin perder el comienzo", sound() > 2.99f);
    check("una sola vez, sin oirse a si mismo", count("F11 pulsada") == 1);
    check("suelta la tecla", !key && count("F11 suelta") == 1);
    check("no hizo falta pedir la voz", asked_open == 0 && opens == 1);
#if CONFIG_BOARD_ZUM
    check("reconoce el chip", count("chip AMBE3000") == 1);
    check("prueba del codec completa", count("50 de 50 tramas") == 1);
    check("sin tramas perdidas ni cortes",
          count("0 perdidas, 0 cortes") == count("perdidas"));
    printf("%s", logs);
#endif

    abrupt = true;
    scene("la app corta el sonido de golpe", 24);
    check("se da cuenta y contesta", fabsf(sound() - 3) < 0.15f);
    abrupt = false;

    talk_to = 90000;
    scene("alguien habla sin parar", 5 + 2 * FULL + 6);
    snprintf(want, sizeof(want), "%.1f s grabados", FULL);
    check("graba lo que cabe y no se queda atascado",
          count(want) == 1 && fabsf(sound() - FULL) < 0.15f &&
              count("F11 suelta") == 1 && count("FALTA DE TIEMPO") == 0);
    talk_to = 8000;

    app_opens = false;
    scene("la app no abre el microfono", 24);
    check("lo pide y contesta", asked_open == 1 && fabsf(sound() - 3) < 0.15f);
    app_opens = true;

#if CONFIG_BOARD_ZUM
    mute_from = 6000;
    mute_to = 6500;
    scene("el chip calla medio segundo", 24);
    check("sigue con lo que tiene", sound() > 2 && !key);

    mute_from = 6000;
    mute_to = 8500;
    talk_to = 12000;
    scene("el chip se cuelga y hay que reiniciarlo", 30);
    check("lo reinicia y contesta", count("lo reinicio") >= 1 &&
          count("no volvio") == 0 && sound() > 1 && !key);
    talk_to = 8000;

    mute_from = 0;
    mute_to = 90000;
    scene("no hay chip", 24);
    check("lo dice y no se bloquea", count("AMBE3000 no contesta") >= 1 &&
          count("F11 pulsada") == 0);

    mute_to = 12000;
    talk_from = 20000;
    talk_to = 23000;
    scene("el chip tarda en aparecer", 34);
    check("lo encuentra solo y contesta", fabsf(sound() - 3) < 0.15f);
    mute_to = 0;
#endif

    talk_from = talk_to = 0;
    button_at = 5000;
    scene("boton pulsado 5 segundos", 10);
    check("transmite pitidos mientras se pulsa",
          key && count("enviando pitidos") == 1 && sound() > 1.5f &&
              sound() < 2.7f);

    printf("FALLOS: %d\n", fails);
    return fails != 0;
}
