#include "bt.h"

#include <inttypes.h>
#include <string.h>

#include "audio.h"
#include "esp_a2dp_api.h"
#include "esp_a2dp_legacy_api.h"
#include "esp_bt.h"
#include "esp_bt_device.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_hf_client_api.h"
#include "esp_hf_client_legacy_api.h"
#include "esp_hidd_api.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "bt";

volatile struct bt_state bt;

static esp_bd_addr_t phone;
static volatile bool known;               /* phone es valido */
static volatile int linked_for;           /* segundos con el telefono */
static uint16_t voice_handle;
static bool hid_ready;

/* --- teclado: el mismo descriptor que bt-gateway, solo la parte de teclas */
#define KEYBOARD_ID 1
#define KEY_F11 0x44
#define HCI_NOT_ALLOWED 0x18              /* no se admite emparejar */
static uint8_t KEYBOARD[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, KEYBOARD_ID,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,       /* modificadores */
    0x95, 0x01, 0x75, 0x08, 0x81, 0x03,       /* byte reservado */
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x05, 0x07, 0x19, 0x00, 0x29, 0xFF, 0x81, 0x00, /* seis teclas */
    0xC0};

bool bt_key(bool down)
{
    uint8_t report[8] = {0};
    report[2] = down ? KEY_F11 : 0;
    if (!bt.hid) {
        return false;
    }
    return esp_bt_hid_device_send_report(ESP_HIDD_REPORT_TYPE_INTRDATA,
                                         KEYBOARD_ID, sizeof(report),
                                         report) == ESP_OK;
}

/* --- emparejar: un solo telefono. Se admite uno nuevo si no hay ninguno o si
 * se pide (dos toques, o la web), y el anterior se borra cuando el nuevo queda.
 *
 * El resto del tiempo se rechaza: si no, al llamar a un telefono que ya nos
 * borro, le saldria una solicitud de emparejamiento cada pocos segundos. */
#define PAIR_TIME 120
static volatile int pair_left;            /* segundos de esa busqueda */
static volatile int strikes;              /* llego al telefono y no nos quiso */

/* De la pila de ESP-IDF (stack/btm_api.h): no hay funcion publica para esto */
void BTM_SetPairableMode(unsigned char allow, unsigned char only_paired);

/* Visible solo si se admite emparejar y no hay nadie. Con todo conectado
 * tampoco se atienden llamadas: esa escucha le quita tiempo a la voz. */
static void visibility(void)
{
    bool open = pair_left || !known;
    bool busy = bt.hfp || bt.a2dp || bt.hid;
    BTM_SetPairableMode(open, false);
    bool all = bt.hfp && bt.a2dp && bt.hid;
    esp_bt_gap_set_scan_mode(all ? ESP_BT_NON_CONNECTABLE : ESP_BT_CONNECTABLE,
                             open && !busy ? ESP_BT_GENERAL_DISCOVERABLE
                                           : ESP_BT_NON_DISCOVERABLE);
}

static void hang_up(void)
{
    if (bt.hid) {
        esp_bt_hid_device_disconnect();
    }
    if (bt.a2dp) {
        esp_a2d_sink_disconnect(phone);
    }
    if (bt.hfp) {
        esp_hf_client_disconnect(phone);
    }
}

/* borra los telefonos emparejados, menos este */
static void forget_all_but(const uint8_t *keep)
{
    esp_bd_addr_t list[8];
    int n = 8;
    if (esp_bt_gap_get_bond_device_list(&n, list) == ESP_OK) {
        for (int i = 0; i < n; i++) {
            if (!keep || memcmp(list[i], keep, sizeof(list[i]))) {
                esp_bt_gap_remove_bond_device(list[i]);
            }
        }
    }
}

static bool is_phone(const uint8_t *bda)
{
    return known && !memcmp(phone, bda, sizeof(phone));
}

/* el telefono ya no nos conoce: no volver a llamarlo */
static void forgotten(void)
{
    ESP_LOGW(TAG, "el telefono borro este equipo: lo olvido");
    known = false;
    strikes = 0;
    forget_all_but(NULL);
    visibility();
}

static void remember(const uint8_t *bda)
{
    memcpy(phone, bda, sizeof(phone));
    known = true;
}

/* La pila llama aqui cuando rechaza emparejar (enlazado con --wrap, ver
 * CMakeLists.txt). Si es nuestro telefono, es que ya no tiene la clave: no
 * hay otro aviso fiable de eso. Se atiende en bt_tick(). */
static volatile bool phone_lost_key;
unsigned char __real_btsnd_hcic_io_cap_req_neg_reply(unsigned char *bda,
                                                     unsigned char why);
unsigned char __wrap_btsnd_hcic_io_cap_req_neg_reply(unsigned char *bda,
                                                     unsigned char why)
{
    if (why == HCI_NOT_ALLOWED && is_phone(bda)) {
        phone_lost_key = true;
    }
    return __real_btsnd_hcic_io_cap_req_neg_reply(bda, why);
}

static void on_gap(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *p)
{
    switch (event) {
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (p->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
            remember(p->auth_cmpl.bda);
            linked_for = pair_left = strikes = 0;
            forget_all_but(p->auth_cmpl.bda);
            visibility();
            ESP_LOGI(TAG, "emparejado con %s", (char *)p->auth_cmpl.device_name);
        } else {
            ESP_LOGW(TAG, "no se pudo emparejar (%d)", p->auth_cmpl.stat);
            if (is_phone(p->auth_cmpl.bda) && !pair_left &&
                (p->auth_cmpl.stat == ESP_BT_STATUS_AUTH_FAILURE ||
                 p->auth_cmpl.stat == ESP_BT_STATUS_AUTH_REJECTED)) {
                forgotten();
            }
        }
        break;
    case ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT:
        if (p->acl_conn_cmpl_stat.stat == ESP_BT_STATUS_SUCCESS &&
            is_phone(p->acl_conn_cmpl_stat.bda)) {
            strikes = strikes + 1;        /* se borra si conecta algo */
        }
        break;
    case ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT: {
        int why = p->acl_disconn_cmpl_stat.reason - ESP_BT_STATUS_BASE_FOR_HCI_ERR;
        if (is_phone(p->acl_disconn_cmpl_stat.bda) && strikes && !pair_left &&
            (why == ESP_HCI_ERR_AUTH_FAIL ||
             why == ESP_HCI_ERR_PIN_OR_KEY_MISSING ||
             why == HCI_NOT_ALLOWED)) {
            forgotten();
        }
        break;
    }
    case ESP_BT_GAP_CFM_REQ_EVT:
        esp_bt_gap_ssp_confirm_reply(p->cfm_req.bda, pair_left || !known);
        break;
    case ESP_BT_GAP_PIN_REQ_EVT: {
        esp_bt_pin_code_t pin = {'0', '0', '0', '0'};
        esp_bt_gap_pin_reply(p->pin_req.bda, pair_left || !known, 4, pin);
        break;
    }
    default:
        break;
    }
}

/* --- voz en los dos sentidos (HFP) */
#define PACKET 480                        /* muestras; sobra: suelen ser 120 */
static struct half down, up;
static volatile uint32_t rx_samples, tx_samples, rx_gap_us;
static int64_t rx_last, voice_since;
static volatile uint32_t second_samples;
static volatile int flow = -1;

static void voice_in(const uint8_t *buf, uint32_t len)
{
    static int16_t x[PACKET];
    int64_t now = esp_timer_get_time();
    int n = len / 2;
    if (rx_last && now - rx_last > rx_gap_us) {
        rx_gap_us = now - rx_last;
    }
    rx_last = now;
    rx_samples += n;
    second_samples += n;
    if (n > PACKET) {
        n = PACKET;
    }
    if (bt.wide) {
        n = half_down(&down, (const int16_t *)buf, n, x);
        on_phone_audio(x, n, true);
    } else {
        on_phone_audio((const int16_t *)buf, n, true);
    }
    /* el telefono marca el ritmo: por cada paquete suyo, uno nuestro */
    esp_hf_client_outgoing_data_ready();
}

static uint32_t voice_out(uint8_t *buf, uint32_t len)
{
    static int16_t x[PACKET];
    int n = len / 2;
    if (n > PACKET) {
        return 0;
    }
    if (bt.wide) {
        on_mic_needed(x, n / 2);
        half_up(&up, x, n / 2, (int16_t *)buf);
    } else {
        on_mic_needed((int16_t *)buf, n);
    }
    tx_samples += n;
    return len;
}

/* Las cuentas del enlace llegan mas tarde, en el orden en que se piden */
enum { REPORT, BEGIN, END };
static volatile uint8_t asked[8];
static volatile uint32_t asked_n, answered_n;

static void ask_counts(int why)
{
    if (bt.sco && asked_n - answered_n < 8) {
        asked[asked_n % 8] = why;
        asked_n = asked_n + 1;            /* antes: contesta otra tarea */
        if (esp_hf_client_pkt_stat_nums_get(voice_handle) != ESP_OK) {
            asked_n = asked_n - 1;
        }
    }
}

void bt_listening(bool begin)
{
    ask_counts(begin ? BEGIN : END);
}

static void counts(const struct hf_client_pkt_status_nums *c)
{
    static uint32_t total, bad;
    static bool begun;
    uint32_t bad_now = c->rx_err + c->rx_none + c->rx_lost;
    int why = asked_n != answered_n ? asked[answered_n % 8] : REPORT;
    answered_n = answered_n + (asked_n != answered_n);
    if (why == BEGIN) {
        total = c->rx_total;
        bad = bad_now;
        begun = true;
    } else if (why == END && begun && c->rx_total > total) {
        begun = false;
        ESP_LOGI(TAG, "de esa voz no llegaron bien %" PRIu32 " paquetes de %"
                 PRIu32 " (%.1f %%)", bad_now - bad, c->rx_total - total,
                 100.0f * (bad_now - bad) / (c->rx_total - total));
    } else if (why == REPORT) {
        ESP_LOGI(TAG, "paquetes de voz: %" PRIu32 " recibidos, %" PRIu32
                 " danados, %" PRIu32 " vacios, %" PRIu32 " perdidos; %" PRIu32
                 " enviados, %" PRIu32 " descartados", c->rx_total, c->rx_err,
                 c->rx_none, c->rx_lost, c->tx_total, c->tx_discarded);
    }
}

static void on_hfp(esp_hf_client_cb_event_t event, esp_hf_client_cb_param_t *p)
{
    switch (event) {
    case ESP_HF_CLIENT_CONNECTION_STATE_EVT:
        if (p->conn_stat.state == ESP_HF_CLIENT_CONNECTION_STATE_SLC_CONNECTED) {
            bt.hfp = true;
            if (pair_left) {              /* el de antes: ahora no */
                hang_up();
                break;
            }
            remember(p->conn_stat.remote_bda);
            linked_for = strikes = 0;
            ESP_LOGI(TAG, "auricular conectado");
        } else if (p->conn_stat.state ==
                   ESP_HF_CLIENT_CONNECTION_STATE_DISCONNECTED) {
            if (bt.hfp) {
                ESP_LOGW(TAG, "auricular desconectado");
            }
            bt.hfp = bt.sco = false;
        }
        visibility();
        break;
    case ESP_HF_CLIENT_AUDIO_STATE_EVT:
        if (p->audio_stat.state == ESP_HF_CLIENT_AUDIO_STATE_CONNECTED ||
            p->audio_stat.state == ESP_HF_CLIENT_AUDIO_STATE_CONNECTED_MSBC) {
            bt.wide = p->audio_stat.state ==
                      ESP_HF_CLIENT_AUDIO_STATE_CONNECTED_MSBC;
            memset(&down, 0, sizeof(down));
            memset(&up, 0, sizeof(up));
            rx_samples = tx_samples = rx_gap_us = 0;
            rx_last = 0;
            voice_since = esp_timer_get_time();
            second_samples = 0;
            voice_handle = p->audio_stat.sync_conn_handle;
            esp_hf_client_register_data_callback(voice_in, voice_out);
            answered_n = asked_n;
            bt.sco = true;
            ESP_LOGI(TAG, "el telefono abrio el microfono Bluetooth (%s)",
                     bt.wide ? "mSBC, 16 kHz" : "CVSD, 8 kHz");
        } else if (p->audio_stat.state ==
                   ESP_HF_CLIENT_AUDIO_STATE_DISCONNECTED) {
            if (bt.sco) {
                ESP_LOGI(TAG, "el telefono cerro el microfono Bluetooth");
            }
            bt.sco = false;
        }
        break;
    case ESP_HF_CLIENT_PKT_STAT_NUMS_GET_EVT:
        counts(&p->pkt_nums);
        break;
    default:
        break;
    }
}

void bt_open_voice(void)
{
    if (bt.hfp && !bt.sco) {
        esp_hf_client_connect_audio(phone);
    }
}

void bt_report(void)
{
    if (!bt.sco) {
        return;
    }
    int64_t now = esp_timer_get_time();
    float secs = (now - voice_since) / 1e6f, rate = bt.wide ? 16000 : 8000;
    ESP_LOGI(TAG, "voz abierta %.0f s: llega el %.1f %%, sale el %.1f %%, "
             "mayor pausa %" PRIu32 " ms", secs,
             100 * rx_samples / (secs * rate), 100 * tx_samples / (secs * rate),
             rx_gap_us / 1000);
    rx_samples = tx_samples = rx_gap_us = 0;
    voice_since = now;
    ask_counts(REPORT);
}

/* --- musica (A2DP): asi suenan muchas apps mientras no abren el microfono */
static volatile uint32_t music_rate = 44100;

static void music_in(const uint8_t *buf, uint32_t len)
{
    static struct mix mix;
    static int16_t x[512];
    const int16_t *in = (const int16_t *)buf;
    for (size_t left = len / 4; left;) {
        size_t part = left > 512 ? 512 : left;
        size_t n = mix_down(&mix, in, part, music_rate, x, 512);
        on_phone_audio(x, n, false);
        in += 2 * part;
        left -= part;
    }
}

static void on_a2dp(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *p)
{
    if (event == ESP_A2D_CONNECTION_STATE_EVT) {
        if (p->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
            bt.a2dp = true;
            if (pair_left) {
                hang_up();
                return;
            }
            remember(p->conn_stat.remote_bda);
            strikes = 0;
            ESP_LOGI(TAG, "musica conectada");
        } else if (p->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
            if (bt.a2dp) {
                ESP_LOGW(TAG, "musica desconectada");
            }
            bt.a2dp = false;
        }
        visibility();
    } else if (event == ESP_A2D_AUDIO_CFG_EVT) {
        int f = p->audio_cfg.mcc.cie.sbc_info.samp_freq;
        music_rate = f & ESP_A2D_SBC_CIE_SF_48K   ? 48000
                     : f & ESP_A2D_SBC_CIE_SF_44K ? 44100
                     : f & ESP_A2D_SBC_CIE_SF_32K ? 32000
                                                  : 16000;
    }
}

/* --- teclado (HID) */
static void on_hid(esp_hidd_cb_event_t event, esp_hidd_cb_param_t *p)
{
    static esp_hidd_app_param_t app = {
        .name = "bt-gateway PTT",
        .description = "Tecla PTT",
        .provider = "HP3ICC",
        .subclass = ESP_HID_CLASS_KBD,
        .desc_list = KEYBOARD,
        .desc_list_len = sizeof(KEYBOARD),
    };
    static esp_hidd_qos_param_t qos;      /* sin exigencias */
    switch (event) {
    case ESP_HIDD_INIT_EVT:
        esp_bt_hid_device_register_app(&app, &qos, &qos);
        break;
    case ESP_HIDD_REGISTER_APP_EVT:
        hid_ready = p->register_app.status == ESP_HIDD_SUCCESS;
        if (!hid_ready) {
            ESP_LOGE(TAG, "no se pudo crear el teclado (%d)",
                     p->register_app.status);
        }
        visibility();
        break;
    case ESP_HIDD_OPEN_EVT:
        if (p->open.status == ESP_HIDD_SUCCESS &&
            p->open.conn_status == ESP_HIDD_CONN_STATE_CONNECTED) {
            bt.hid = true;
            if (pair_left) {
                hang_up();
                break;
            }
            remember(p->open.bd_addr);
            strikes = 0;
            ESP_LOGI(TAG, "teclado conectado");
            visibility();
        } else if (p->open.status != ESP_HIDD_SUCCESS) {
            ESP_LOGW(TAG, "el telefono no acepto el teclado (%d)",
                     p->open.status);
        }
        break;
    case ESP_HIDD_CLOSE_EVT:
    case ESP_HIDD_VC_UNPLUG_EVT:
        if (p->close.conn_status == ESP_HIDD_CONN_STATE_DISCONNECTED) {
            if (bt.hid) {
                ESP_LOGW(TAG, "teclado desconectado");
            }
            bt.hid = false;
            visibility();
        }
        break;
    case ESP_HIDD_GET_REPORT_EVT: {
        uint8_t report[8] = {0};
        esp_bt_hid_device_send_report(p->get_report.report_type, KEYBOARD_ID,
                                      sizeof(report), report);
        break;
    }
    default:
        break;
    }
}

/* --- reconexion: primero se deja la iniciativa al telefono */
void bt_tick(void)
{
    static int wait, empty;
    linked_for++;
    flow = bt.sco ? (int)(100 * second_samples / (bt.wide ? 16000 : 8000)) : -1;
    second_samples = 0;
    empty = flow == 0 ? empty + 1 : 0;
    if (empty == 4) {
        ESP_LOGE(TAG, "el microfono Bluetooth esta abierto, pero el telefono "
                 "no manda nada por el");
    }
    if (phone_lost_key) {
        phone_lost_key = false;
        if (known && !pair_left) {
            forgotten();
        }
    }
    if (pair_left && --pair_left == 0) {
        ESP_LOGW(TAG, "nadie se emparejo%s", known ? ": sigo con el telefono "
                 "de antes" : "");
        visibility();
        wait = 0;
    }
    if (!known || pair_left || --wait > 0) {
        return;
    }
    if (!bt.hfp) {
        esp_hf_client_connect(phone);
        /* contesta pero no nos acepta: cada vez con mas calma */
        wait = strikes < 3 ? 15 : strikes < 6 ? 60 : 300;
    } else if (linked_for > 8 && !bt.hid && hid_ready) {
        esp_bt_hid_device_connect(phone);
        wait = 10;
    } else if (linked_for > 12 && !bt.a2dp) {
        esp_a2d_sink_connect(phone);
        wait = 15;
    }
}

void bt_forget(void)
{
    known = false;
    pair_left = strikes = 0;
    hang_up();
    forget_all_but(NULL);
    visibility();
    ESP_LOGW(TAG, "telefono olvidado: borra tambien este equipo en el telefono");
}

void bt_pair(void)
{
    pair_left = PAIR_TIME;
    hang_up();
    visibility();
    ESP_LOGI(TAG, "visible para emparejar durante %d segundos", PAIR_TIME);
}

int bt_voice_flow(void)
{
    return flow;
}

int bt_pairing(void)
{
    return pair_left ? pair_left : known ? 0 : -1;
}

void bt_start(const char *name)
{
    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_BLE));
    esp_bt_controller_config_t config = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&config));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT));
    esp_bluedroid_config_t host = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bluedroid_init_with_cfg(&host));
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_bt_gap_register_callback(on_gap));
    esp_bt_gap_set_device_name(name);
    esp_bt_io_cap_t none = ESP_BT_IO_CAP_NONE;
    esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &none, sizeof(none));

    ESP_ERROR_CHECK(esp_a2d_register_callback(on_a2dp));
    ESP_ERROR_CHECK(esp_a2d_sink_init());
    ESP_ERROR_CHECK(esp_a2d_sink_register_data_callback(music_in));
    ESP_ERROR_CHECK(esp_hf_client_register_callback(on_hfp));
    ESP_ERROR_CHECK(esp_hf_client_init());
    ESP_ERROR_CHECK(esp_bt_hid_device_register_callback(on_hid));
    ESP_ERROR_CHECK(esp_bt_hid_device_init());

    /* auricular con microfono: servicios de audio y reproduccion */
    esp_bt_cod_t cod = {.major = 4, .minor = 1, .service = 0x120};
    esp_bt_gap_set_cod(cod, ESP_BT_INIT_COD);

    int n = 1;
    if (esp_bt_gap_get_bond_device_num() > 0 &&
        esp_bt_gap_get_bond_device_list(&n, &phone) == ESP_OK && n > 0) {
        known = true;
        ESP_LOGI(TAG, "buscando el telefono ya emparejado");
    } else {
        ESP_LOGI(TAG, "empareja el telefono con \"%s\"", name);
    }
    visibility();
}
