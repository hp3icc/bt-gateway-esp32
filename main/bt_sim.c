/* Un telefono de mentira, para probar el programa entero en QEMU. La app
 * abre el microfono con F11 y habla por la "llamada". Ordenes: t (habla 3 s),
 * T (5 s), c (se conecta o se desconecta). */
#include <math.h>

#include "audio.h"
#include "bt.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "telefono";
volatile struct bt_state bt;
static esp_timer_handle_t h;
static volatile int talk;                 /* muestras por decir */
static volatile bool key;
static float energy;
static int heard, silent, holes, last_hole, t;

static void every(void *arg)              /* 60 muestras cada 7,5 ms */
{
    int16_t x[60] = {0};
    if (!bt.sco) {
        return;
    }
    for (int i = 0; talk > 0 && i < 60; i++, t++, talk--) {
        float v = 0;
        for (int h = 1; h < 8; h++) {     /* vocal que sube y baja */
            v += sinf(2 * (float)M_PI * 150 * h * t / RATE) / h;
        }
        x[i] = 4000 * v * (0.75f + 0.25f * sinf(t / 900.0f));
    }
    on_phone_audio(x, 60, true);
    on_mic_needed(x, 60);
    if (key) {
        float p = 0;
        for (int i = 0; i < 60; i++) {
            p += (float)x[i] * x[i];
        }
        if (p / 60 > 100 * 100) {
            if (heard && silent > 2) {    /* huecos en medio de la voz */
                holes++;
                last_hole = heard;
            }
            silent = 0;
            heard++;
            energy += p / 60;
        } else {
            silent++;
        }
    }
}

bool bt_key(bool down)
{
    if (!bt.hid) {
        return false;
    }
    if (down && !key) {
        heard = holes = silent = 0;
        energy = 0;
    } else if (!down && key) {
        ESP_LOGI(TAG, "OYO %.1f s de voz a %.0f dBFS, %d huecos (el ultimo a "
                 "los %.2f s)",
                 heard * 0.0075f,
                 heard ? 10 * log10f(energy / heard / 1073741824.0f) : -99,
                 holes, holes ? last_hole * 0.0075f : 0);
    }
    key = down;
    return true;
}

void bt_start(const char *name)
{
    esp_timer_create_args_t args = {.callback = every, .name = "telefono"};
    bt.hfp = bt.hid = bt.a2dp = bt.sco = bt.wide = true;
    esp_timer_create(&args, &h);
    esp_timer_start_periodic(h, 7500);
}

void bt_simulate(int c)
{
    if (c == 't' || c == 'T') {
        talk = (c == 't' ? 3 : 5) * RATE;
        ESP_LOGI(TAG, "HABLA %d s", c == 't' ? 3 : 5);
    } else if (c == 'q') {
        esp_timer_stop(h);
    } else if (c == 'c') {
        bt.hfp = bt.hid = bt.a2dp = bt.sco = !bt.hfp;
        ESP_LOGI(TAG, "conectado: %d", bt.hfp);
    }
}

void bt_open_voice(void) { bt.sco = true; }
void bt_tick(void) {}
void bt_forget(void) { ESP_LOGI(TAG, "OLVIDADO"); }
static int pairing;
void bt_pair(void)
{
    pairing = 120;
    ESP_LOGI(TAG, "EMPAREJANDO");
}
int bt_pairing(void) { return pairing; }
int bt_voice_flow(void) { return bt.sco ? 100 : -1; }
void bt_report(void) {}
void bt_listening(bool begin) {}

/* El AMBE3000, por la red: un AMBEServer en el equipo que corre QEMU, porque
 * el puerto serie emulado es mucho mas lento que el de verdad */
#include <fcntl.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "net.h"

static int chip = -1;

int sim_write(int port, const void *data, size_t n)
{
    if (chip < 0) {
        struct sockaddr_in to = {.sin_family = AF_INET,
                                 .sin_port = htons(2460),
                                 .sin_addr.s_addr = inet_addr("10.0.2.2")};
        while (!net_up()) {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        chip = socket(AF_INET, SOCK_DGRAM, 0);
        connect(chip, (struct sockaddr *)&to, sizeof(to));
        fcntl(chip, F_SETFL, O_NONBLOCK);
    }
    return send(chip, data, n, 0);
}

int sim_read(int port, void *data, size_t n, int wait)
{
    static uint8_t buf[400];
    static int have, at;
    if (at >= have) {
        at = 0;
        have = chip < 0 ? 0 : recv(chip, buf, sizeof(buf), 0);
        if (have <= 0) {
            return have = 0;
        }
    }
    int k = have - at < (int)n ? have - at : (int)n;
    memcpy(data, buf + at, k);
    at += k;
    return k;
}
