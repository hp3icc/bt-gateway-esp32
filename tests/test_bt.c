/* Emparejar, olvidar y reconectar: bt.c de verdad, con las cabeceras de
 * ESP-IDF y una pila Bluetooth de mentira.
 * B=$IDF_PATH/components/bt; gcc -Itests/stubs -Imain \
 *   -I$B/host/bluedroid/api/include/api -I$B/common/api/include/api \
 *   -I$B/include/esp32/include -I$IDF_PATH/components/esp_common/include \
 *   tests/test_bt.c main/audio.c -lm -o /tmp/b && /tmp/b */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* el arranque del controlador no se prueba */
#define __ESP_BT_H__
#define ESP_BT_MODE_BLE 1
#define ESP_BT_MODE_CLASSIC_BT 2
typedef int esp_bt_controller_config_t;
#define BT_CONTROLLER_INIT_CONFIG_DEFAULT() 0
#define esp_bt_controller_mem_release(m) 0
#define esp_bt_controller_init(c) ((void)(c), 0)
#define esp_bt_controller_enable(m) 0
#include "../main/bt.c"

unsigned char __real_btsnd_hcic_io_cap_req_neg_reply(unsigned char *b,
                                                     unsigned char w) { return 1; }

static int fails;
static void check(const char *what, bool ok)
{
    printf("%s  %s\n", ok ? "BIEN " : "FALLO", what);
    fails += !ok;
}

static char logs[8000];
void test_log(char level, const char *fmt, ...)
{
    va_list a;
    size_t n = strlen(logs);
    va_start(a, fmt);
    vsnprintf(logs + n, sizeof(logs) - n, fmt, a);
    va_end(a);
    strncat(logs, "\n", sizeof(logs) - strlen(logs) - 1);
}

static esp_bd_addr_t A = {1, 1, 1, 1, 1, 1}, B = {2, 2, 2, 2, 2, 2};
static esp_bd_addr_t bonds[8];
static int nbonds, calls, hangs;
static bool pairable, visible, reachable;
static esp_bd_addr_t called;

void BTM_SetPairableMode(unsigned char allow, unsigned char only)
{
    pairable = allow;
}
esp_err_t esp_bt_gap_set_scan_mode(esp_bt_connection_mode_t c,
                                   esp_bt_discovery_mode_t d)
{
    reachable = c == ESP_BT_CONNECTABLE;
    visible = d == ESP_BT_GENERAL_DISCOVERABLE;
    return 0;
}
int esp_bt_gap_get_bond_device_num(void) { return nbonds; }
esp_err_t esp_bt_gap_get_bond_device_list(int *n, esp_bd_addr_t *l)
{
    *n = *n < nbonds ? *n : nbonds;
    memcpy(l, bonds, *n * sizeof(*l));
    return 0;
}
esp_err_t esp_bt_gap_remove_bond_device(esp_bd_addr_t b)
{
    for (int i = 0; i < nbonds; i++) {
        if (!memcmp(bonds[i], b, 6)) {
            memmove(bonds[i], bonds[i + 1], (--nbonds - i) * 6);
            return 0;
        }
    }
    return 0;
}
static bool bonded(const uint8_t *b)
{
    for (int i = 0; i < nbonds; i++) {
        if (!memcmp(bonds[i], b, 6)) {
            return true;
        }
    }
    return false;
}
esp_err_t esp_hf_client_connect(esp_bd_addr_t b)
{
    calls++;
    memcpy(called, b, 6);
    return 0;
}
static void hfp(const uint8_t *who, int state)
{
    esp_hf_client_cb_param_t p = {.conn_stat.state = state};
    memcpy(p.conn_stat.remote_bda, who, 6);
    on_hfp(ESP_HF_CLIENT_CONNECTION_STATE_EVT, &p);
}
esp_err_t esp_hf_client_disconnect(esp_bd_addr_t b) { hangs++; return 0; }
esp_err_t esp_a2d_sink_connect(esp_bd_addr_t b) { return 0; }
esp_err_t esp_a2d_sink_disconnect(esp_bd_addr_t b) { return 0; }
esp_err_t esp_bt_hid_device_connect(esp_bd_addr_t b) { return 0; }
esp_err_t esp_bt_hid_device_disconnect(void) { return 0; }
esp_err_t esp_bt_gap_ssp_confirm_reply(esp_bd_addr_t b, bool a) { return 0; }
static bool pin_ok;
esp_err_t esp_bt_gap_pin_reply(esp_bd_addr_t b, bool a, uint8_t n,
                               esp_bt_pin_code_t c) { pin_ok = a; return 0; }
/* lo que esta prueba no mira */
esp_err_t esp_bluedroid_init_with_cfg(esp_bluedroid_config_t *c) { return 0; }
esp_err_t esp_bluedroid_enable(void) { return 0; }
esp_err_t esp_bt_gap_register_callback(esp_bt_gap_cb_t c) { return 0; }
esp_err_t esp_bt_gap_set_device_name(const char *n) { return 0; }
esp_err_t esp_bt_gap_set_security_param(esp_bt_sp_param_t t, void *v,
                                        uint8_t n) { return 0; }
esp_err_t esp_bt_gap_set_cod(esp_bt_cod_t c, esp_bt_cod_mode_t m) { return 0; }
esp_err_t esp_a2d_register_callback(esp_a2d_cb_t c) { return 0; }
esp_err_t esp_a2d_sink_init(void) { return 0; }
esp_err_t esp_a2d_sink_register_data_callback(esp_a2d_sink_data_cb_t c) { return 0; }
esp_err_t esp_hf_client_register_callback(esp_hf_client_cb_t c) { return 0; }
esp_err_t esp_hf_client_init(void) { return 0; }
esp_err_t esp_hf_client_register_data_callback(
    esp_hf_client_incoming_data_cb_t i, esp_hf_client_outgoing_data_cb_t o) { return 0; }
void esp_hf_client_outgoing_data_ready(void) {}
esp_err_t esp_hf_client_connect_audio(esp_bd_addr_t b) { return 0; }
esp_err_t esp_hf_client_pkt_stat_nums_get(uint16_t h) { return 0; }
esp_err_t esp_bt_hid_device_register_callback(esp_hd_cb_t c) { return 0; }
esp_err_t esp_bt_hid_device_init(void) { return 0; }
esp_err_t esp_bt_hid_device_register_app(esp_hidd_app_param_t *a,
    esp_hidd_qos_param_t *i, esp_hidd_qos_param_t *o) { return 0; }
esp_err_t esp_bt_hid_device_send_report(esp_hidd_report_type_t t, uint8_t i,
    uint16_t n, uint8_t *d) { return 0; }
void on_phone_audio(const int16_t *x, int n, bool call) {}
void on_mic_needed(int16_t *x, int n) {}
int64_t esp_timer_get_time(void) { return 0; }

/* --- lo que hace el telefono */
static void acl(const uint8_t *who, int reason)          /* 0: se une */
{
    esp_bt_gap_cb_param_t p = {0};
    if (!reason) {
        memcpy(p.acl_conn_cmpl_stat.bda, who, 6);
        on_gap(ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT, &p);
    } else {
        memcpy(p.acl_disconn_cmpl_stat.bda, who, 6);
        p.acl_disconn_cmpl_stat.reason = ESP_BT_STATUS_BASE_FOR_HCI_ERR + reason;
        on_gap(ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT, &p);
    }
}
static void paired(const uint8_t *who, int stat)
{
    esp_bt_gap_cb_param_t p = {.auth_cmpl.stat = stat};
    memcpy(p.auth_cmpl.bda, who, 6);
    if (!stat && !bonded(who)) {
        memcpy(bonds[nbonds++], who, 6);
    }
    on_gap(ESP_BT_GAP_AUTH_CMPL_EVT, &p);
}
static void drop(const uint8_t *who)
{
    hfp(who, ESP_HF_CLIENT_CONNECTION_STATE_DISCONNECTED);
    acl(who, 0x16);
}
static void join(const uint8_t *who)
{
    acl(who, 0);
    hfp(who, ESP_HF_CLIENT_CONNECTION_STATE_SLC_CONNECTED);
}
static void wait_s(int s)
{
    while (s--) {
        bt_tick();
    }
}
static void start(const uint8_t *one)
{
    printf("---\n");
    logs[0] = 0;
    nbonds = calls = hangs = 0;
    memset((void *)&bt, 0, sizeof(bt));
    known = false;
    pair_left = strikes = 0;
    if (one) {
        memcpy(bonds[nbonds++], one, 6);
    }
    bt_start("prueba");
}

int main(void)
{
    start(NULL);
    check("nueva: visible y admite emparejar", visible && pairable &&
          bt_pairing() == -1);
    wait_s(60);
    check("y no llama a nadie", calls == 0);
    paired(A, 0);
    join(A);
    check("emparejada: ya no es visible ni admite otro", !visible &&
          !pairable && bt_pairing() == 0 && bonded(A));

    start(A);
    check("encendida con telefono: no admite otro", !visible && !pairable);
    wait_s(40);
    check("lo busca", calls >= 2 && !memcmp(called, A, 6));
    acl(A, 0);                            /* contesta, pero nos borro */
    paired(A, ESP_BT_STATUS_AUTH_FAILURE);
    calls = 0;
    wait_s(600);
    check("el telefono borro la placa: lo olvida y no llama mas",
          !calls && !nbonds && visible && pairable && bt_pairing() == -1);

    start(A);
    wait_s(1);
    acl(A, 0);
    acl(A, 0x06);                         /* corta: falta la clave */
    calls = 0;
    wait_s(600);
    check("lo mismo si solo corta la conexion", !calls && !nbonds && visible);

    start(A);
    wait_s(1);
    acl(A, 0);                            /* rechaza la placa, corte generico */
    __wrap_btsnd_hcic_io_cap_req_neg_reply(A, 0x18);
    acl(A, 0x16);
    wait_s(1);
    calls = 0;
    wait_s(600);
    check("lo mismo si el rechazo sale de la placa", !calls && !nbonds &&
          visible);
    start(A);
    __wrap_btsnd_hcic_io_cap_req_neg_reply(B, 0x18);
    wait_s(1);
    check("un extraño que prueba no cambia nada", bonded(A) && !visible);

    start(A);
    join(A);
    hfp(A, ESP_HF_CLIENT_CONNECTION_STATE_DISCONNECTED);
    acl(A, 0x05);
    check("una sesion normal que se corta no lo olvida", bonded(A) && known);
    calls = 0;
    wait_s(40);
    check("y vuelve a buscarlo", calls >= 2);

    start(A);
    for (int i = 0; i < 40; i++) {        /* ocupado, sin rechazar la clave */
        wait_s(15);
        acl(A, 0);
        acl(A, 0x13);
    }
    check("si contesta y no acepta, llama con calma", calls < 12 && calls > 4 &&
          bonded(A));
    join(A);
    check("y al aceptar, todo normal", strikes == 0 && bt.hfp);

    start(A);
    join(A);
    bt_pair();
    check("dos toques: suelta al de ahora", hangs == 1);
    drop(A);
    check("visible y admite emparejar", visible && pairable && bt_pairing() == 120);
    calls = hangs = 0;
    join(A);
    check("si el de antes vuelve, no lo coge", hangs == 1 && bonded(A));
    drop(A);
    wait_s(30);
    check("no lo llama mientras tanto", calls == 0);
    paired(B, 0);
    join(B);
    check("entra el nuevo y se borra el anterior", bonded(B) && !bonded(A) &&
          nbonds == 1 && bt.hfp && !visible && !pairable && !bt_pairing());

    start(A);
    bt_pair();
    paired(B, ESP_BT_STATUS_AUTH_FAILURE);
    check("un intento fallido no cierra la busqueda", bt_pairing() == 120);
    wait_s(119);
    check("sigue hasta el final", visible);
    wait_s(1);
    check("nadie vino: conserva el de antes", !visible && !pairable &&
          bonded(A) && !bt_pairing());
    calls = 0;
    wait_s(20);
    check("y lo vuelve a buscar", calls >= 1 && !memcmp(called, A, 6));

    start(A);
    bt_pair();
    paired(A, 0);
    join(A);
    check("emparejar otra vez el mismo", bonded(A) && nbonds == 1 && bt.hfp);

    esp_bt_gap_cb_param_t pin = {0};
    on_gap(ESP_BT_GAP_PIN_REQ_EVT, &pin);
    check("con telefono, un extraño no entra con 0000", !pin_ok);

    esp_hf_client_cb_param_t v = {.audio_stat.state =
                                      ESP_HF_CLIENT_AUDIO_STATE_CONNECTED};
    static uint8_t pcm[120];
    on_hfp(ESP_HF_CLIENT_AUDIO_STATE_EVT, &v);    /* voz sencilla */
    for (int i = 0; i < 133; i++) {
        voice_in(pcm, sizeof(pcm));               /* un segundo */
    }
    bt_tick();
    check("cuenta la voz sencilla que llega", bt_voice_flow() == 99 && !bt.wide);
    check("la que sale tiene el tamaño pedido", voice_out(pcm, 120) == 120);
    logs[0] = 0;
    wait_s(6);
    check("avisa una vez si el canal va vacio", bt_voice_flow() == 0 &&
          strstr(logs, "no manda nada"));
    v.audio_stat.state = ESP_HF_CLIENT_AUDIO_STATE_DISCONNECTED;
    on_hfp(ESP_HF_CLIENT_AUDIO_STATE_EVT, &v);
    bt_tick();
    check("cerrado", bt_voice_flow() == -1);

    bt_forget();
    drop(A);
    check("olvidar", !nbonds && visible && pairable && bt_pairing() == -1);
    calls = 0;
    wait_s(100);
    check("y no llama a nadie", !calls);
    printf("FALLOS: %d\n", fails);
    return fails != 0;
}
