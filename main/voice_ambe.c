/* La voz por el AMBE3000: al grabar se codifica y al repetir se decodifica. */
#include <inttypes.h>
#include <math.h>
#include <string.h>

#include "audio.h"
#include "board.h"
#include "driver/uart.h"
#include "dv3k.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "voice.h"

#define PORT UART_NUM_2
#define BAUD 460800
#define MAX_FRAMES (30 * 50)              /* 30 s ocupan 13,5 KB */
#define AT_ONCE 2                         /* tramas dentro del chip */
#define WAITING 16                        /* tramas por codificar */
#define AHEAD 10                          /* decodificadas por delante */

static const char *TAG = "ambe";

static uint8_t ambe[MAX_FRAMES][DV3K_BYTES];
static volatile int stored, sent, got;    /* codificadas; pedidas; oidas */
static int accepted;                      /* tramas grabadas, aun sin codificar */
static volatile bool replaying;
static StreamBufferHandle_t waiting, ready;
static struct dv3k parser;
static uint8_t packet[DV3K_MAX];

static bool alive;
static int inside, silent;                /* en el chip; veces sin respuesta */
static int64_t asked[AT_ONCE], heard_at;
static uint32_t slowest_us, answers, lost;
static volatile uint32_t gaps;
static uint64_t total_us;

static void write_packet(size_t n)
{
    uart_write_bytes(PORT, packet, n);
}

/* espera una respuesta de control; en reply queda desde el campo */
static size_t wait_control(uint8_t *reply, size_t max, int ms)
{
    int64_t limit = esp_timer_get_time() + ms * 1000;
    uint8_t b;
    while (esp_timer_get_time() < limit) {
        while (uart_read_bytes(PORT, &b, 1, 0) == 1) {
            size_t n = dv3k_byte(&parser, b);
            if (n && parser.buf[3] == DV3K_CONTROL) {
                n = n - 4 > max ? max : n - 4;
                memcpy(reply, parser.buf + 4, n);
                return n;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return 0;
}

static bool ask(const uint8_t *fields, size_t n, uint8_t *reply, size_t max)
{
    write_packet(dv3k_control(packet, fields, n));
    for (int i = 0; i < 3; i++) {         /* pueden colarse avisos viejos */
        size_t got_n = wait_control(reply, max, 200);
        if (got_n && reply[0] == fields[0]) {
            return true;
        }
    }
    return false;
}

static bool start_chip(void)
{
    static const uint8_t PRODID[] = {0x30}, VERSION[] = {0x31},
                         INIT[] = {0x0B, 0x03};
    static bool shown;
    uint8_t reply[64], name[64] = {0}, version[64] = {0};
    for (int attempt = 0; attempt < 3; attempt++) {
        gpio_set_level(AMBE_RESET, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level(AMBE_RESET, 1);
        parser.n = 0;
        wait_control(reply, sizeof(reply), 500);      /* aviso de "listo" */
        memcpy(packet, DV3K_NO_PARITY, sizeof(DV3K_NO_PARITY));
        write_packet(sizeof(DV3K_NO_PARITY));
        wait_control(reply, sizeof(reply), 200);
        if (ask(PRODID, 1, name, sizeof(name) - 1) &&
            ask(VERSION, 1, version, sizeof(version) - 1) &&
            ask(DV3K_RATE_DMR, sizeof(DV3K_RATE_DMR), reply, sizeof(reply)) &&
            ask(INIT, sizeof(INIT), reply, sizeof(reply))) {
            if (!shown) {
                ESP_LOGI(TAG, "chip %s, version %s", (char *)name + 1,
                         (char *)version + 1);
            }
            shown = true;
            inside = silent = 0;
            return true;
        }
    }
    return false;
}

static void handle(size_t n)
{
    int16_t pcm[FRAME];
    bool speech = dv3k_get_speech(parser.buf, n, pcm);
    uint8_t *slot = ambe[stored < MAX_FRAMES ? stored : 0];
    if (!speech && !dv3k_get_channel(parser.buf, n, slot)) {
        return;
    }
    if (inside) {
        uint32_t us = esp_timer_get_time() - asked[0];
        asked[0] = asked[1];
        inside--;
        slowest_us = us > slowest_us ? us : slowest_us;
        total_us += us;
        answers++;
    }
    silent = 0;
    heard_at = esp_timer_get_time();
    if (!speech) {
        stored = stored + (stored < MAX_FRAMES);
    } else if (replaying) {
        if (xStreamBufferSend(ready, pcm, sizeof(pcm), 0) != sizeof(pcm)) {
            gaps++;                       /* no cupo entera */
        }
        got = got + 1;
    }
}

static void into_chip(size_t n)
{
    int64_t now = esp_timer_get_time();
    write_packet(n);
    if (!inside) {
        heard_at = now;
    }
    asked[inside++] = now;
}

void voice_tick(void)
{
    uint8_t in[128];
    int n;
    if (!alive) {
        return;
    }
    while ((n = uart_read_bytes(PORT, in, sizeof(in), 0)) > 0) {
        for (int i = 0; i < n; i++) {
            size_t length = dv3k_byte(&parser, in[i]);
            if (length) {
                handle(length);
            }
        }
    }
    if (inside && esp_timer_get_time() - heard_at > 200000) {
        lost += inside;
        if (replaying) {                  /* no esperarlas para siempre */
            got = got + inside;
        } else {
            accepted -= inside;
        }
        inside = 0;
        if (++silent >= 5) {
            ESP_LOGE(TAG, "el chip no contesta: lo reinicio");
            alive = start_chip();
            if (!alive) {
                ESP_LOGE(TAG, "el chip no volvio");
            }
        }
    }
    while (inside < AT_ONCE) {
        int16_t pcm[FRAME];
        if (xStreamBufferBytesAvailable(waiting) >= sizeof(pcm)) {
            xStreamBufferReceive(waiting, pcm, sizeof(pcm), 0);
            into_chip(dv3k_speech(packet, pcm));
        } else if (replaying && stored >= accepted && sent < stored &&
                   /* que quepa entera: Bluetooth se lleva trozos sueltos */
                   (sent - got + 1) * sizeof(pcm) +
                           xStreamBufferBytesAvailable(ready) <=
                       AHEAD * sizeof(pcm)) {
            into_chip(dv3k_channel(packet, ambe[sent]));
            sent = sent + 1;
        } else {
            break;
        }
    }
}

void voice_clear(void)
{
    replaying = false;
    stored = accepted = sent = got = 0;
    xStreamBufferReset(waiting);
    xStreamBufferReset(ready);
}

bool voice_record(const int16_t *x)
{
    if (accepted >= MAX_FRAMES) {
        return false;
    }
    if (xStreamBufferSend(waiting, x, 2 * FRAME, 0) == 2 * FRAME) {
        accepted++;
    } else {
        lost++;
    }
    return accepted < MAX_FRAMES;
}

float voice_recorded(void)
{
    return accepted / 50.0f;
}

void voice_replay(void)
{
    sent = got = 0;
    xStreamBufferReset(ready);
    replaying = true;
}

void voice_mic(int16_t *x, int n)
{
    size_t have = xStreamBufferReceive(ready, x, 2 * n, 0);
    memset((uint8_t *)x + have, 0, 2 * n - have);
    if (have < 2u * n && got < stored) {
        gaps++;
    }
}

bool voice_played(void)
{
    return !alive || (stored >= accepted && got >= stored &&
                      xStreamBufferBytesAvailable(ready) == 0);
}

void voice_status(void)
{
    if (!alive) {
        ESP_LOGE(TAG, "el AMBE3000 no contesta: no hay eco");
        alive = ready && start_chip();    /* se sigue intentando */
    } else if (answers) {
        ESP_LOGI(TAG, "%" PRIu32 " tramas, %.1f ms cada una (la mas lenta "
                 "%.1f), %" PRIu32 " perdidas, %" PRIu32 " cortes", answers,
                 total_us / 1000.0f / answers, slowest_us / 1000.0f, lost,
                 gaps);
    }
    answers = slowest_us = lost = gaps = total_us = 0;
}

/* un segundo de vocal inventada, ida y vuelta */
static void self_test(void)
{
    int16_t x[FRAME];
    float in = 0, out = 0;
    voice_clear();
    for (int f = 0, t = 0; f < 50; f++) {
        for (int i = 0; i < FRAME; i++, t++) {
            float v = 0;
            for (int h = 1; h < 20; h++) {    /* voz de 150 Hz */
                v += sinf(2 * (float)M_PI * 150 * h * t / RATE) / h;
            }
            x[i] = 5000 * v;
        }
        in += powf(10, audio_dbfs(x, FRAME) / 10);
        while (!voice_record(x)) {
        }
        for (int i = 0; i < 4; i++) {
            voice_tick();
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
    voice_replay();
    int64_t limit = esp_timer_get_time() + 3000000;
    int frames = 0;
    while (!voice_played() && esp_timer_get_time() < limit) {
        voice_tick();
        while (xStreamBufferBytesAvailable(ready) >= sizeof(x)) {
            xStreamBufferReceive(ready, x, sizeof(x), 0);
            out += powf(10, audio_dbfs(x, FRAME) / 10);
            frames++;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    ESP_LOGI(TAG, "prueba del codec: %d de 50 tramas, entra a %.0f dBFS y "
             "vuelve a %.0f", frames, 10 * log10f(in / 50),
             frames && out > 0 ? 10 * log10f(out / frames) : NO_LEVEL);
    voice_status();
    voice_clear();
}

bool voice_ready(void)
{
    return alive;
}

void voice_begin(void)
{
    uart_config_t config = {.baud_rate = BAUD,
                            .data_bits = UART_DATA_8_BITS,
                            .parity = UART_PARITY_DISABLE,
                            .stop_bits = UART_STOP_BITS_1,
                            .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                            .source_clk = UART_SCLK_DEFAULT};
    gpio_config_t reset = {.pin_bit_mask = 1ULL << AMBE_RESET,
                           .mode = GPIO_MODE_OUTPUT};
    waiting = xStreamBufferCreate(WAITING * 2 * FRAME, 1);
    ready = xStreamBufferCreate(AHEAD * 2 * FRAME, 1);
    if (!waiting || !ready) {
        ESP_LOGE(TAG, "no queda memoria");
        ready = NULL;
        return;
    }
    ESP_ERROR_CHECK(gpio_config(&reset));
    ESP_ERROR_CHECK(uart_driver_install(PORT, 2048, 2048, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PORT, &config));
    ESP_ERROR_CHECK(uart_set_pin(PORT, AMBE_TX, AMBE_RX, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
    alive = start_chip();
    if (alive) {
        self_test();
    } else {
        ESP_LOGE(TAG, "el AMBE3000 no contesta");
    }
}
