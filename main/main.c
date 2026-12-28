/* El programa principal: une la app del telefono con DMR o YSF.
 *
 *   app a red   lo que suena en la app (deteccion de voz) se transmite
 *   red a app   la voz de la red sale por el microfono Bluetooth, con F11
 *   eco         de prueba: lo que suena en la app se graba y se le devuelve
 *
 * El boton: un toque envia pitidos a la app; dos, permite emparejar otro
 * telefono; 10 segundos lo borra todo, como de fabrica. En el DevKit V1 solo hay eco. */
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
#include "freertos/semphr.h"
#include "gateway.h"
#include "net.h"
#include "oled.h"
#include "store.h"
#include "web.h"
#endif

#define NAME "bt-gateway-esp32"
#ifndef REPORT_SECONDS
#define REPORT_SECONDS 60                 /* cada cuanto se resume */
#endif

static const char *TAG = "eco";

enum state { IDLE, HEARING, PAUSE, OPENING, TALKING, TAIL };
static enum state state;
static bool from_net;                     /* lo que se envia viene de la red */
static bool net_done;                     /* y la red ya termino */
static bool net_blocked;                  /* PTT cortado: hasta que calle */
#define MAX_TIME 180                      /* s de PTT seguido, con DMR o YSF */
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

/* Lo mas fuerte que llega por cada via, se use o no: 0 llamada, 1 musica */
static volatile float peak[2] = {NO_LEVEL, NO_LEVEL};
static int level[2] = {(int)NO_LEVEL, (int)NO_LEVEL};
static bool mic_refused;

void on_phone_audio(const int16_t *x, int n, bool call)
{
    float now = n > 0 ? audio_dbfs(x, n) : NO_LEVEL;
    if (now > peak[!call]) {
        peak[!call] = now;
    }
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

static struct vox vox = {.threshold = -40, .attack = 3, .hang = 40};
static int must_be_quiet;                 /* tramas de silencio que faltan */

/* un aviso, como mucho cada 10 segundos */
static bool time_to_warn(void)
{
    static int64_t next;
    int64_t now = esp_timer_get_time();
    if (now < next) {
        return false;
    }
    next = now + 10000000;
    return true;
}

#if CONFIG_BOARD_ZUM
static struct settings cfg;
#define NETWORK (cfg.mode != MODE_ECHO)

static bool to_network(void)
{
    struct link_status link;
    if (link_send()) {
        return true;
    }
    link_get(&link);
    if (time_to_warn()) {
        ESP_LOGW(TAG, "no se puede transmitir: %s", link.problem);
    }
    return false;
}
#else
#define NETWORK false
#define link_sending() false
#define link_send_end()
#define to_network() false
#endif
static float loud;
static int64_t last_frame;

static void recorded(void)
{
    ESP_LOGI(TAG, "la app callo: %.1f s %s, de hasta %.0f dBFS",
             voice_recorded(), NETWORK ? "de voz" : "grabados", loud);
    bt_listening(false);
    vox.active = false;
    vox.above = vox.below = 0;
    if (NETWORK) {
        link_send_end();
        enter(IDLE);
    } else {
        enter(PAUSE);
    }
}

/* Lo oido justo antes de detectar la voz: asi no se pierde el comienzo */
#define BEFORE 8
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
    if (must_be_quiet) {                  /* tras el limite de tiempo */
        must_be_quiet = level > vox.threshold ? vox.hang : must_be_quiet - 1;
        return;
    }
    int change = vox_push(&vox, level);
    bool still_sending = link_sending();
    if (change == 1 && (!NETWORK || to_network())) {
        /* si aun salia el final de la voz anterior, se sigue detras */
        if (!still_sending) {
            voice_clear();
        }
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
        bool late = NETWORK && elapsed() > MAX_TIME;
        if (late) {
            ESP_LOGW(TAG, "limite de tiempo: la app no deja de sonar");
            must_be_quiet = vox.hang;
        }
        if (change == -1 || !room || late) {
            recorded();
        }
    } else {
        memcpy(before[before_n++ % BEFORE], x, sizeof(before[0]));
    }
}

static bool mic_asked, by_button;

/* ------------------------------------------------------------- el boton */
#define BEEP_TIME 5                       /* s de pitidos con un toque */
#define ERASE_TIME 10                     /* s de boton para borrar todo */
#define TAP_GAP 450                       /* ms para el segundo toque */
#define ERASE_SHOW 3                      /* desde cuando se avisa */
static bool was_down = true;              /* al arrancar no cuenta */
static int64_t pressed, released;
static int taps;
static bool tapped;
static int erase_in;                      /* segundos que faltan; 0: no */
static volatile int64_t erase_at, restart_at;     /* pedidos por la web */
static volatile enum { NOTHING, PAIR, FORGET } phone_order;

static void restart(bool erase)
{
    if (state == OPENING || state == TALKING) {
        release();
    }
#if CONFIG_BOARD_ZUM
    link_stop();
#endif
    if (erase) {
        ESP_LOGW(TAG, "borro todos los ajustes y el telefono emparejado");
        nvs_flash_deinit();
        ESP_ERROR_CHECK_WITHOUT_ABORT(nvs_flash_erase());
    }
    ESP_LOGW(TAG, "reinicio");
    vTaskDelay(pdMS_TO_TICKS(300));
#if CONFIG_SIMULATOR
    bt_simulate('q');                     /* QEMU no reinicia sus relojes */
#endif
    esp_restart();
}

static void let_go(void);

static void watch_button(void)
{
    int64_t now = esp_timer_get_time();
    bool down = gpio_get_level(BUTTON) == 0;
    int held = pressed ? (now - pressed) / 1000 : 0;       /* ms */
    tapped = false;
    erase_in = 0;
    if (down && !was_down) {
        pressed = now;
    } else if (!down) {
        if (held > 30 && held < 1500) {
            taps++;
            released = now;
        } else if (held) {
            taps = 0;
        }
        pressed = 0;
        if (taps && now - released > TAP_GAP * 1000) {
            tapped = taps == 1;
            if (taps == 2) {
                phone_order = PAIR;
            }
            taps = 0;
        }
    } else if (held >= ERASE_TIME * 1000) {
        restart(true);
    } else if (held >= ERASE_SHOW * 1000) {
        erase_in = ERASE_TIME - held / 1000;
    }
    was_down = down;
    if (phone_order) {
        if (state == OPENING || state == TALKING) {
            let_go();
        }
        phone_order == PAIR ? bt_pair() : bt_forget();
        phone_order = NOTHING;
    }
    if (erase_at && now > erase_at) {
        restart(true);
    }
    if (restart_at && now > restart_at) {
        restart(false);
    }
}

static void let_go(void)
{
    release();
    if (from_net && !net_done) {
        net_blocked = true;               /* no volver a pulsar a media voz */
    }
    from_net = false;
    enter(TAIL);
}

static void step(void)
{
    switch (state) {
    case IDLE:
        if (tapped && bt.hfp) {
            by_button = true;
            mic_asked = from_net = false;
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
            by_button = mic_asked = from_net = false;
            voice_replay();
            press();
            enter(OPENING);
        }
        break;
    case OPENING:                         /* a que el telefono abra la voz */
        if (bt.sco && elapsed() > 0.4f) {
            mic_refused = false;
            beeps.n = 0;
            source = by_button ? BEEPS : ECHO;
            ESP_LOGI(TAG, "enviando %s", by_button  ? "pitidos"
                                         : from_net ? "la voz de la red"
                                                    : "el eco");
            enter(TALKING);
        } else if (!mic_asked && elapsed() > 2) {
            mic_asked = true;
            ESP_LOGW(TAG, "la app no abrio el microfono: lo pido yo");
            bt_open_voice();
        } else if (elapsed() > 6) {
            mic_refused = true;
            if (time_to_warn()) {
                ESP_LOGE(TAG, "el telefono no abre el microfono Bluetooth");
            }
            /* con DMR o YSF, la tecla sigue pulsada mientras hablen */
            if (!from_net || net_done || elapsed() > MAX_TIME) {
                let_go();
            }
        }
        break;
    case TALKING:
        if (by_button ? elapsed() > BEEP_TIME : voice_played()) {
            ESP_LOGI(TAG, "enviados %.1f s", elapsed());
            source = SILENCE;
            vTaskDelay(pdMS_TO_TICKS(200));
            let_go();
        } else if (!bt.sco || elapsed() > (from_net ? MAX_TIME : 60)) {
            ESP_LOGE(TAG, "%s", bt.sco ? "limite de tiempo"
                                       : "el telefono cerro el microfono");
            let_go();
        }
        break;
    case TAIL:                            /* que el eco no se oiga a si mismo */
        if (elapsed() > 1.5f) {
            enter(IDLE);
        }
        break;
    }
}

#if CONFIG_BOARD_ZUM
/* ------------------------------------------------ lo que pide la conexion */
bool link_take(uint8_t *ambe)
{
    return voice_take(ambe);
}

bool link_coming(void)
{
    return voice_coming();
}

bool link_voice(const uint8_t *ambe)
{
    if (!from_net) {
        if (net_blocked || (state != IDLE && state != TAIL) || link_sending()) {
            return false;                 /* habla la app: es semiduplex */
        }
        if (!bt.hfp || !bt.hid || !voice_ready()) {
            if (time_to_warn()) {
                ESP_LOGW(TAG, "voz de la red descartada: %s",
                         voice_ready() ? "no hay telefono conectado"
                                       : "el AMBE3000 no contesta");
            }
            return false;
        }
        by_button = mic_asked = net_done = false;
        from_net = true;
        voice_clear();
        voice_more(true);
        voice_replay();
        press();
        enter(OPENING);
    }
    return voice_put(ambe);
}

void link_voice_end(void)
{
    net_blocked = false;
    net_done = true;
    voice_more(false);
}

/* --------------------------------------------------- lo que pide la web */
static SemaphoreHandle_t lock;
static struct settings saved;             /* con el candado */
/* la pantalla y la web preguntan antes de que haya un primer estado */
static struct gateway_status shown = {.state = "libre"};
static volatile bool new_settings;

void gateway_get(struct gateway_status *o)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *o = shown;
    xSemaphoreGive(lock);
}

void gateway_settings(struct settings *o)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *o = saved;
    xSemaphoreGive(lock);
}

bool gateway_apply(const struct settings *s, bool *again)
{
    if (!store_save(s)) {
        return false;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    *again = !settings_same_net(s, &saved);
    if (*again) {                         /* tras contestar a la web */
        restart_at = esp_timer_get_time() + 1000000;
    }
    saved = *s;
    new_settings = true;
    xSemaphoreGive(lock);
    return true;
}

void gateway_erase(void)
{
    erase_at = esp_timer_get_time() + 1000000;
}

void gateway_phone(bool pair)
{
    phone_order = pair ? PAIR : FORGET;
}

static void publish(void)
{
    static const char *const NAMES[] = {"libre", "app", "app", "telefono",
                                        "telefono", "libre"};
    if (new_settings) {
        if (state == HEARING) {
            recorded();
        }
        xSemaphoreTake(lock, portMAX_DELAY);
        cfg = saved;
        new_settings = false;
        xSemaphoreGive(lock);
        ESP_LOGI(TAG, "modo %s", MODE_NAMES[cfg.mode]);
        link_start(&cfg);
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    shown = (struct gateway_status){
        .mode = cfg.mode, .state = NAMES[state], .phone = bt.hfp,
        .keyboard = bt.hid, .music = bt.a2dp, .mic = bt.sco,
        .cable = net_cable(), .rotated = cfg.oled_rotated,
        .brightness = cfg.brightness,
        .reset_in = erase_in, .pairing = bt_pairing(),
        .call_level = level[0], .music_level = level[1],
        .mic_refused = mic_refused, .wide = bt.wide,
        .flow = bt_voice_flow()};
    if (cfg.mode == MODE_DMR) {
        snprintf(shown.where, sizeof(shown.where), "TG %" PRIu32, cfg.dmr_tg);
    } else if (cfg.mode == MODE_YSF) {
        snprintf(shown.where, sizeof(shown.where), cfg.ysf_dgid
                 ? "DG-ID %u" : "Reflector", cfg.ysf_dgid);
    } else {
        strcpy(shown.where, "Prueba de audio");
    }
    snprintf(shown.address, sizeof(shown.address), "%s", net_address());
    link_get(&shown.link);
    xSemaphoreGive(lock);
}
#endif

static void light(int ms)
{
    bool on = erase_in                               ? ms / 50 % 2
              : state == TALKING || state == OPENING ? ms / 100 % 2
              : bt.hfp && bt.hid                   ? true
              : bt.hfp || bt.a2dp || bt.hid        ? ms / 250 % 2
                                                   : ms / 1000 % 2;
    gpio_set_level(LED, on);
#if CONFIG_BOARD_ZUM
    if (NETWORK && net_up()) {            /* fija: dentro del servidor */
        gpio_set_level(NET_LED, shown.link.online || ms / 250 % 2);
    } else {
        gpio_set_level(NET_LED, net_up());
    }
#endif
}

static void status(void)
{
    ESP_LOGI(TAG, "auricular %s, teclado %s, musica %s, microfono %s; "
             "llega: llamada %d dBFS, musica %d dBFS; "
             "memoria libre %u (minimo %u)%s", bt.hfp ? "si" : "NO",
             bt.hid ? "si" : "NO", bt.a2dp ? "si" : "NO",
             bt.sco ? "abierto" : "cerrado", level[0], level[1],
             (unsigned)esp_get_free_heap_size(),
             (unsigned)esp_get_minimum_free_heap_size(),
             dropped ? "; SE PERDIO AUDIO POR FALTA DE TIEMPO" : "");
    dropped = 0;
    bt_report();
    voice_status();
#if CONFIG_BOARD_ZUM
    net_status();
    if (NETWORK) {
        ESP_LOGI(TAG, "modo %s: %s%s", MODE_NAMES[cfg.mode],
                 shown.link.online ? "conectado" : "SIN CONEXION, ",
                 shown.link.problem);
    }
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
        watch_button();
        voice_tick();
        int64_t now = esp_timer_get_time();
#if CONFIG_BOARD_ZUM
        link_tick(now / 1000);
        publish();
#endif
        step();
        light(now / 1000);
        if (now - second > 1000000) {
            second = now;
            for (int i = 0; i < 2; i++) {
                level[i] = peak[i];
                peak[i] = NO_LEVEL;
            }
            mic_refused = mic_refused && bt.hfp && !bt.sco;
            bt_tick();
            if (++seconds % REPORT_SECONDS == 0) {
                status();
            }
        }
        int c = getchar();
        if (c == 'x') {
            bt_forget();
        } else if (c == 'e') {
            status();
#if CONFIG_SIMULATOR
        } else if (c > 0) {
            bt_simulate(c);
#endif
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
    /* avisos internos de Bluetooth y de la web que no indican un fallo */
    esp_log_level_set("BT_APPL", ESP_LOG_NONE);
    esp_log_level_set("BT_HCI", ESP_LOG_ERROR);
    esp_log_level_set("i2c.master", ESP_LOG_NONE);     /* sin pantalla */
    esp_log_level_set("BT_L2CAP", ESP_LOG_ERROR);
    esp_log_level_set("httpd_uri", ESP_LOG_ERROR);
    esp_log_level_set("httpd_txrx", ESP_LOG_ERROR);
#if CONFIG_BOARD_ZUM
    lock = xSemaphoreCreateMutex();
    configASSERT(lock);
    store_load(&saved);
    new_settings = true;
    net_start(&saved);
    web_start();
    oled_start();
#endif
    vTaskDelay(pdMS_TO_TICKS(1000));      /* que Bluetooth tome su memoria */
    voice_begin();
    ESP_LOGI(TAG, "boton %s: 1 toque, pitidos; 2, emparejar; %d segundos, "
             "borrar todo",
             BUTTON_NAME, ERASE_TIME);
#if CONFIG_SIMULATOR
    ESP_LOGI(TAG, "pila sin usar al arrancar: %u",
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
#endif
    xTaskCreatePinnedToCore(run, "eco", 8192, NULL, 10, NULL, 1);
}
