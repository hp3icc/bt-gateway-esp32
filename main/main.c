/* Prueba de Bluetooth (DevKit V1) y del codec y la red (ZUM AMBE).
 *
 * Lo que suena en la app se graba y, al callar, se devuelve por el microfono
 * Bluetooth con F11 pulsada: un eco. Con el boton se transmite un tono.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "board.h"
#include "bt.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "voice.h"
#if CONFIG_BOARD_ZUM
#include "net.h"
#endif

#define NAME "bt-gateway-esp32"

static const char *TAG = "eco";

enum state { IDLE, HEARING, PAUSE, OPENING, TALKING, TAIL };
static enum state state;
static int64_t since;                     /* cuando empezo el estado */

/* --- lo que se envia al telefono, visto desde la tarea de Bluetooth */
enum source { SILENCE, BEEPS, ECHO };
static volatile enum source source;
static struct beep beeps;

void on_mic_needed(int16_t *x, int n)
{
    if (source == BEEPS) {
        beep_fill(&beeps, x, n, RATE);
        return;
    }
    if (source == ECHO) {
        voice_mic(x, n);
    } else {
        memset(x, 0, n * sizeof(*x));
    }
}

/* --- lo que llega del telefono */
static StreamBufferHandle_t incoming;
static volatile bool from_call;
static volatile uint32_t dropped;

void on_phone_audio(const int16_t *x, int n, bool call)
{
    /* con la voz abierta, la musica no cuenta */
    if (n <= 0 || (!call && bt.sco)) {
        return;
    }
    from_call = call;
    if (xStreamBufferSend(incoming, x, n * 2, 0) != (size_t)n * 2) {
        dropped++;
    }
}

static void enter(enum state s)
{
    state = s;
    since = esp_timer_get_time();
}

static float elapsed(void)
{
    return (esp_timer_get_time() - since) / 1e6f;
}

static void press(void)
{
    if (bt_key(true)) {
        ESP_LOGI(TAG, "PTT: F11 pulsada");
    } else {
        ESP_LOGE(TAG, "PTT: no hay teclado conectado");
    }
}

static void release(void)
{
    source = SILENCE;
    bt_key(false);
    ESP_LOGI(TAG, "PTT: F11 suelta");
}

static struct vox vox = {.threshold = -40, .attack = 3, .hang = 30};
static float loud;
static int64_t last_frame;

static void recorded(void)
{
    ESP_LOGI(TAG, "la app callo: %.1f s grabados, de hasta %.0f dBFS",
             voice_recorded(), loud);
    bt_listening(false);
    vox.active = false;
    vox.above = vox.below = 0;
    enter(PAUSE);
}

/* Lo oido justo antes de detectar la voz: asi no se pierde el comienzo */
#define BEFORE 5
static int16_t before[BEFORE][FRAME];
static unsigned before_n;

/* 20 ms de audio de la app */
static void heard(const int16_t *x)
{
    float level = audio_dbfs(x, FRAME);
    last_frame = esp_timer_get_time();
    /* no oirse a si mismo */
    if (!voice_ready() || (state != IDLE && state != HEARING)) {
        vox.active = false;
        vox.above = vox.below = 0;
        before_n = 0;
        return;
    }
    int change = vox_push(&vox, level);
    if (change == 1) {
        voice_clear();
        loud = NO_LEVEL;
        enter(HEARING);
        bt_listening(true);
        for (unsigned i = before_n > BEFORE ? before_n - BEFORE : 0;
             i < before_n; i++) {
            voice_record(before[i % BEFORE]);
        }
        before_n = 0;
        ESP_LOGI(TAG, "suena la app (%s)", from_call ? "llamada" : "musica");
    }
    if (state == HEARING) {
        loud = level > loud ? level : loud;
        bool room = voice_record(x);
        if (change == -1 || !room) {
            recorded();
        }
    } else {
        memcpy(before[before_n++ % BEFORE], x, sizeof(before[0]));
    }
}

static void step(void)
{
    static bool asked, by_button;
    bool button = gpio_get_level(BUTTON) == 0;
    switch (state) {
    case IDLE:
        if (button && bt.hfp) {
            by_button = true;
            asked = false;
            press();
            enter(OPENING);
        }
        break;
    case HEARING:
        /* algunas apps cortan el sonido sin mandar silencio */
        if (esp_timer_get_time() - last_frame > 600000) {
            recorded();
        }
        break;
    case PAUSE:
        if (elapsed() > 1.5f) {
            by_button = asked = false;
            voice_replay();
            press();
            enter(OPENING);
        }
        break;
    case OPENING:                         /* a que el telefono abra la voz */
        if (bt.sco && elapsed() > 0.4f) {
            beeps.n = 0;
            source = by_button ? BEEPS : ECHO;
            ESP_LOGI(TAG, "enviando %s", by_button ? "pitidos" : "el eco");
            enter(TALKING);
        } else if (!asked && elapsed() > 2) {
            asked = true;
            ESP_LOGW(TAG, "la app no abrio el microfono: lo pido yo");
            bt_open_voice();
        } else if (elapsed() > 6) {
            ESP_LOGE(TAG, "el telefono no abre el microfono Bluetooth");
            release();
            enter(TAIL);
        }
        break;
    case TALKING:
        if (by_button ? !button : voice_played()) {
            ESP_LOGI(TAG, "enviados %.1f s", elapsed());
            source = SILENCE;
            vTaskDelay(pdMS_TO_TICKS(200));
            release();
            enter(TAIL);
        } else if (!bt.sco || elapsed() > 60) {
            ESP_LOGE(TAG, "%s", bt.sco ? "limite de tiempo"
                                       : "el telefono cerro el microfono");
            release();
            enter(TAIL);
        }
        break;
    case TAIL:                            /* que el eco no se oiga a si mismo */
        if (elapsed() > 1.5f && !button) {
            enter(IDLE);
        }
        break;
    }
}

static void light(int ms)
{
    bool on = state == TALKING || state == OPENING ? ms / 100 % 2
              : bt.hfp && bt.hid                   ? true
              : bt.hfp || bt.a2dp || bt.hid        ? ms / 250 % 2
                                                   : ms / 1000 % 2;
    gpio_set_level(LED, on);
#if CONFIG_BOARD_ZUM
    gpio_set_level(NET_LED, net_up());
#endif
}

static void status(void)
{
    ESP_LOGI(TAG, "auricular %s, teclado %s, musica %s, microfono %s; "
             "memoria libre %u (minimo %u)%s", bt.hfp ? "si" : "NO",
             bt.hid ? "si" : "NO", bt.a2dp ? "si" : "NO",
             bt.sco ? "abierto" : "cerrado",
             (unsigned)esp_get_free_heap_size(),
             (unsigned)esp_get_minimum_free_heap_size(),
             dropped ? "; SE PERDIO AUDIO POR FALTA DE TIEMPO" : "");
    dropped = 0;
    bt_report();
    voice_status();
#if CONFIG_BOARD_ZUM
    net_status();
#endif
}

static void run(void *arg)
{
    static int16_t x[FRAME];
    int64_t second = 0;
    dropped = 0;                          /* durante el arranque no cuenta */
    for (int seconds = 0;;) {
        while (xStreamBufferBytesAvailable(incoming) >= sizeof(x)) {
            xStreamBufferReceive(incoming, x, sizeof(x), 0);
            heard(x);
        }
        voice_tick();
        step();
        int64_t now = esp_timer_get_time();
        light(now / 1000);
        if (now - second > 1000000) {
            second = now;
            bt_tick();
            if (++seconds % 10 == 0) {
                status();
            }
        }
        int c = getchar();
        if (c == 'x') {
            bt_forget();
        } else if (c == 'e') {
            status();
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();     /* aqui se guardan los emparejados */
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_LOGI(TAG, "%s %s para %s", NAME, esp_app_get_description()->version,
             BOARD);

    gpio_config_t button = {.pin_bit_mask = 1ULL << BUTTON,
                            .mode = GPIO_MODE_INPUT,
                            .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config_t led = {.pin_bit_mask = 1ULL << LED, .mode = GPIO_MODE_OUTPUT};
#if CONFIG_BOARD_ZUM
    led.pin_bit_mask |= 1ULL << NET_LED;
#endif
    ESP_ERROR_CHECK(gpio_config(&button));
    ESP_ERROR_CHECK(gpio_config(&led));

    incoming = xStreamBufferCreate(8192, 1);     /* medio segundo */
    configASSERT(incoming);
    bt_start(NAME);
#if CONFIG_BOARD_ZUM
    net_start();
#endif
    vTaskDelay(pdMS_TO_TICKS(1000));      /* que Bluetooth tome su memoria */
    voice_begin();
    ESP_LOGI(TAG, "boton %s: transmitir pitidos", BUTTON_NAME);
    xTaskCreatePinnedToCore(run, "eco", 6144, NULL, 10, NULL, 1);
}
