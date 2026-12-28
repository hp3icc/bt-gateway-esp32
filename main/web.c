#include "web.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "gateway.h"
#include "net.h"

#define SESSIONS 4
#define IDLE_US (60 * 60 * 1000000LL)     /* una hora sin usarla */
#define TRIES 5
#define PENALTY_US (60 * 1000000LL)
#define MAX_BODY 2500

static const char *TAG = "web";
extern const char PAGE[] asm("_binary_index_html_start");
extern const char PAGE_END[] asm("_binary_index_html_end");

/* --- sesiones: solo las toca la tarea del servidor web */
static struct {
    char key[33];
    int64_t used;
} sessions[SESSIONS];
static int failed;
static int64_t failed_at;

static int session_of(httpd_req_t *req)
{
    char key[33];
    size_t n = sizeof(key);
    int64_t now = esp_timer_get_time();
    if (httpd_req_get_cookie_val(req, "sesion", key, &n) != ESP_OK ||
        strlen(key) != 32) {
        return -1;
    }
    for (int i = 0; i < SESSIONS; i++) {
        if (sessions[i].key[0] && !strcmp(sessions[i].key, key)) {
            if (now - sessions[i].used > IDLE_US) {
                sessions[i].key[0] = 0;
                return -1;
            }
            sessions[i].used = now;
            return i;
        }
    }
    return -1;
}

static esp_err_t answer(httpd_req_t *req, const char *status, const char *json)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t refuse(httpd_req_t *req, const char *status, const char *why)
{
    char text[200], json[230];
    json_text(text, sizeof(text), why);
    snprintf(json, sizeof(json), "{\"error\":%s}", text);
    return answer(req, status, json);
}

/* Cuerpo JSON de una orden. Exigir el tipo impide que otra pagina las mande. */
static cJSON *body(httpd_req_t *req)
{
    char type[40] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type));
    if (strncmp(type, "application/json", 16) || req->content_len > MAX_BODY) {
        return NULL;
    }
    char *text = calloc(1, req->content_len + 1);
    size_t have = 0;
    while (text && have < req->content_len) {
        int n = httpd_req_recv(req, text + have, req->content_len - have);
        if (n <= 0) {
            free(text);
            return NULL;
        }
        have += n;
    }
    cJSON *j = text ? cJSON_Parse(text) : NULL;
    free(text);
    return j;
}

static esp_err_t page(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, PAGE, PAGE_END - PAGE - 1);
}

static esp_err_t status(httpd_req_t *req)
{
    struct gateway_status g;
    char problem[200], talker[100], json[900];
    gateway_get(&g);
    json_text(problem, sizeof(problem), g.link.problem);
    json_text(talker, sizeof(talker), g.link.talker);
    snprintf(json, sizeof(json),
             "{\"version\":\"%s\",\"mode\":\"%s\",\"state\":\"%s\","
             "\"phone\":%d,\"keyboard\":%d,\"mic\":%d,\"online\":%d,"
             "\"problem\":%s,\"talker\":%s,\"sending\":%d,\"internet\":%d,"
             "\"pairing\":%d,\"music\":%d,\"call_level\":%d,\"music_level\":%d,"
             "\"mic_refused\":%d,\"wide\":%d,\"flow\":%d,\"logged\":%d}", esp_app_get_description()->version,
             MODE_NAMES[g.mode], g.state, g.phone, g.keyboard, g.mic,
             g.link.online, problem, talker,
             g.link.sending && !g.link.announcing, net_internet(),
             g.pairing, g.music, g.call_level, g.music_level, g.mic_refused,
             g.wide, g.flow, session_of(req) >= 0);
    return answer(req, "200 OK", json);
}

static bool same(const char *a, const char *b)
{
    size_t n = strlen(a), m = strlen(b);
    unsigned char diff = n != m;          /* sin delatar donde difieren */
    for (size_t i = 0; i < n; i++) {
        diff |= a[i] ^ b[m ? i % m : 0];
    }
    return !diff;
}

static esp_err_t login(httpd_req_t *req)
{
    struct settings s;
    char cookie[100];
    int64_t now = esp_timer_get_time();
    if (failed >= TRIES && now - failed_at < PENALTY_US) {
        return refuse(req, "429 Too Many Requests",
                      "demasiados intentos: espera un minuto");
    }
    cJSON *j = body(req);
    const char *given = cJSON_GetStringValue(cJSON_GetObjectItem(j, "password"));
    gateway_settings(&s);
    bool good = given && same(given, s.web_password);
    cJSON_Delete(j);
    if (!good) {
        failed = failed >= TRIES ? 1 : failed + 1;
        failed_at = now;
        return refuse(req, "401 Unauthorized", "contraseña incorrecta");
    }
    failed = 0;
    int slot = 0;                         /* la libre o la mas antigua */
    for (int i = 1; i < SESSIONS; i++) {
        if (!sessions[i].key[0] || (sessions[slot].key[0] &&
                                    sessions[i].used < sessions[slot].used)) {
            slot = i;
        }
    }
    for (int i = 0; i < 4; i++) {
        snprintf(sessions[slot].key + 8 * i, 9, "%08" PRIx32, esp_random());
    }
    sessions[slot].used = now;
    snprintf(cookie, sizeof(cookie),
             "sesion=%s; Path=/; HttpOnly; SameSite=Strict", sessions[slot].key);
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    return answer(req, "200 OK", "{}");
}

static esp_err_t logout(httpd_req_t *req)
{
    int i = session_of(req);
    if (i >= 0) {
        sessions[i].key[0] = 0;
    }
    return answer(req, "200 OK", "{}");
}

static esp_err_t settings_read(httpd_req_t *req)
{
    struct settings s;
    char json[1400];
    if (session_of(req) < 0) {
        return refuse(req, "401 Unauthorized", "hay que entrar");
    }
    gateway_settings(&s);
    settings_json(&s, json, sizeof(json));
    return answer(req, "200 OK", json);
}

static esp_err_t settings_write(httpd_req_t *req)
{
    struct settings s;
    int mine = session_of(req);
    char why[100] = "";
    if (mine < 0) {
        return refuse(req, "401 Unauthorized", "hay que entrar");
    }
    cJSON *j = body(req), *item;
    if (!cJSON_IsObject(j)) {
        cJSON_Delete(j);
        return refuse(req, "400 Bad Request", "orden no valida");
    }
    gateway_settings(&s);
    bool changed = false;
    cJSON_ArrayForEach(item, j) {
        const char *v = cJSON_GetStringValue(item);
        if (!v || (strstr(item->string, "password") && !*v)) {
            continue;                     /* vacia: se queda la que habia */
        }
        const char *bad = settings_set(&s, item->string, v);
        if (bad) {
            snprintf(why, sizeof(why), "%.20s: %s", item->string, bad);
            break;
        }
        changed |= !strcmp(item->string, "web_password");
    }
    cJSON_Delete(j);
    if (why[0]) {
        return refuse(req, "400 Bad Request", why);
    }
    const char *wrong = settings_check(&s);
    if (wrong) {
        return refuse(req, "400 Bad Request", wrong);
    }
    bool restart = false;
    if (!gateway_apply(&s, &restart)) {
        return refuse(req, "500 Internal Server Error", "no se pudo guardar");
    }
    for (int i = 0; changed && i < SESSIONS; i++) {
        if (i != mine) {                  /* las demas dejan de valer */
            sessions[i].key[0] = 0;
        }
    }
    return answer(req, "200 OK", restart ? "{\"restart\":true}" : "{}");
}

static esp_err_t phone(httpd_req_t *req)
{
    if (session_of(req) < 0) {
        return refuse(req, "401 Unauthorized", "hay que entrar");
    }
    cJSON *j = body(req);
    const char *v = cJSON_GetStringValue(cJSON_GetObjectItem(j, "action"));
    bool pair = v && !strcmp(v, "pair"), forget = v && !strcmp(v, "forget");
    cJSON_Delete(j);
    if (!pair && !forget) {
        return refuse(req, "400 Bad Request", "orden no valida");
    }
    gateway_phone(pair);
    return answer(req, "200 OK", "{}");
}

static esp_err_t erase(httpd_req_t *req)
{
    if (session_of(req) < 0) {
        return refuse(req, "401 Unauthorized", "hay que entrar");
    }
    cJSON *j = body(req);
    bool sure = cJSON_IsTrue(cJSON_GetObjectItem(j, "sure"));
    cJSON_Delete(j);
    if (!sure) {
        return refuse(req, "400 Bad Request", "orden no valida");
    }
    gateway_erase();
    return answer(req, "200 OK", "{}");
}

void web_start(void)
{
    static const httpd_uri_t ROUTES[] = {
        {.uri = "/", .method = HTTP_GET, .handler = page},
        {.uri = "/api/status", .method = HTTP_GET, .handler = status},
        {.uri = "/api/login", .method = HTTP_POST, .handler = login},
        {.uri = "/api/logout", .method = HTTP_POST, .handler = logout},
        {.uri = "/api/settings", .method = HTTP_GET, .handler = settings_read},
        {.uri = "/api/settings", .method = HTTP_POST,
         .handler = settings_write},
        {.uri = "/api/phone", .method = HTTP_POST, .handler = phone},
        {.uri = "/api/erase", .method = HTTP_POST, .handler = erase},
    };
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    httpd_handle_t server;
    config.stack_size = 7168;
    config.max_uri_handlers = 10;
    config.core_id = 1;
    config.task_priority = 3;             /* la voz va primero */
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "no se pudo abrir la pagina web");
        return;
    }
    for (size_t i = 0; i < sizeof(ROUTES) / sizeof(ROUTES[0]); i++) {
        httpd_register_uri_handler(server, &ROUTES[i]);
    }
}
