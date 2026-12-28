#include "link.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <netinet/in.h>

#include "ambe_bits.h"
#include "dmr_frames.h"
#include "esp_log.h"
#include "ysf_frames.h"

#define SILENT_FOR 30000                  /* sin noticias: se perdio */
#define RETRY 8000
#define PING 5000
#define MAX_TALK_GAP 1500                 /* se perdio el cierre */
#define ROOM_WAIT 2000                    /* DG-ID: espera, y tramas */
#define ROOM_FRAMES 100
#define HEADERS 3

static const char *TAG = "red";

static enum { OFF, WAITING, RESOLVING, LOGIN, ONLINE } phase;
static struct settings cfg;
static bool dmr;
static int s = -1;
static int64_t now, at, heard, pinged;    /* at: limite o proximo intento */
static int step, tries;
static char problem[64];
static uint8_t in[600], out[DMR_LOGIN];

static void lost(const char *why)
{
    if (strcmp(why, problem)) {
        snprintf(problem, sizeof(problem), "%s", why);
        ESP_LOGW(TAG, "%s", problem);
    }
    if (s >= 0) {
        close(s);
        s = -1;
    }
    phase = WAITING;
    at = now + RETRY;
}

static void put(const void *data, size_t n)
{
    if (s >= 0) {
        send(s, data, n, 0);              /* si se pierde, ya hay limites */
    }
}

/* un aviso DMR: la etiqueta y nuestro ID */
static size_t tagged(const char *tag, const void *more, size_t n)
{
    size_t t = strlen(tag);
    memcpy(out, tag, t);
    for (int i = 0; i < 4; i++) {
        out[t++] = cfg.dmr_id >> (24 - 8 * i);
    }
    memcpy(out + t, more, n);
    return t + n;
}

static size_t ysf_tag(const char *tag)
{
    return snprintf((char *)out, sizeof(out), "%s%-10.10s", tag, cfg.callsign);
}

static void keepalive(void)
{
    put(out, dmr ? tagged("RPTPING", "", 0) : ysf_tag("YSFP"));
    pinged = now;
}

/* ------------------------------------------------------------ red -> app */
static struct {
    bool on;
    uint8_t stream[20];
    char who[16];
    int64_t last;
    uint8_t first[10][9];                 /* antes de pulsar el PTT */
    int held;                             /* -1: ya se entregan */
    int dt;                               /* YSF: tipo de la ultima trama */
    bool warned;
} rx = {.dt = -1};

static void talk_end(void)
{
    if (rx.on) {
        ESP_LOGI(TAG, "termino %s", rx.who);
        rx.on = false;
        rx.who[0] = 0;
        if (rx.held < 0) {
            link_voice_end();
        }
    }
}

/* Llega voz; true si es de la conversacion en curso */
static bool talk(const uint8_t *stream, size_t n, const char *who)
{
    if (!rx.on) {
        rx.on = true;
        rx.held = 0;
        memset(rx.stream, 0, sizeof(rx.stream));
        memcpy(rx.stream, stream, n);
        snprintf(rx.who, sizeof(rx.who), "%s", who);
        ESP_LOGI(TAG, "habla %s", rx.who);
    } else if (memcmp(rx.stream, stream, n)) {
        return false;                     /* ya habla otro */
    }
    rx.last = now;
    return true;
}

static void voice(const uint8_t *ambe)
{
    /* un toque de PTT sin voz (uno o dos paquetes) no llega a la app */
    int enough = 2 * (dmr ? 3 : 5);
    if (rx.held >= 0 && rx.held < enough) {
        memcpy(rx.first[rx.held++], ambe, 9);
        return;
    }
    if (rx.held >= 0) {
        rx.held = -1;
        for (int i = 0; i < enough; i++) {
            link_voice(rx.first[i]);
        }
    }
    link_voice(ambe);
}

static void dmr_in(const uint8_t *p, size_t n)
{
    struct dmr_rx r;
    char who[16];
    if (!memcmp(p, "MSTPONG", 7)) {
        heard = now;
    } else if (!memcmp(p, "MSTNAK", 6) || !memcmp(p, "MSTCL", 5)) {
        talk_end();
        lost("el servidor cerro la conexion");
    } else if (dmr_parse(p, n, &r) && !r.private_call && r.dst == cfg.dmr_tg) {
        if (r.control && r.type == DMR_TERMINATOR) {
            if (rx.on && !memcmp(rx.stream, r.stream, 4)) {
                talk_end();
            }
        } else if (r.voice) {
            snprintf(who, sizeof(who), "ID %" PRIu32, r.src);
            for (int i = 0; talk(r.stream, 4, who) && i < 3; i++) {
                voice(r.ambe + 9 * i);
            }
        }
    }
}

static void ysf_in(const uint8_t *p, size_t n)
{
    char who[11];
    struct ysf_fich f;
    const uint8_t *stream = p + 4;        /* equipo mas indicativo */
    if (!memcmp(p, "YSFP", 4)) {
        heard = now;
        return;
    }
    if (memcmp(p, "YSFD", 4) || n != YSF_PACKET) {
        return;
    }
    heard = now;
    memcpy(who, p + 14, 10);
    who[10] = 0;
    for (int i = 9; i >= 0 && who[i] == ' '; i--) {
        who[i] = 0;
    }
    bool same = rx.on && !memcmp(rx.stream, stream, 20);
    bool good = ysf_read_fich(p + 35, &f);
    if ((p[34] & 1) || (good && f.fi == YSF_END)) {
        if (same) {
            talk_end();
        }
        rx.warned = false;
        return;
    }
    if (good && f.fi == YSF_HEADER) {
        rx.dt = -1;
        rx.warned = false;
        return;
    }
    if (good) {
        rx.dt = f.dt;
    } else if (!same) {
        return;                           /* FICH danado: se sigue igual */
    }
    if (rx.dt == YSF_DN) {
        for (int i = 0; talk(stream, 20, who) && i < 5; i++) {
            uint8_t bits[49], ambe[9];
            ysf_read_voice(p + 35, i, bits);
            ambe_from_49(bits, ambe);
            voice(ambe);
        }
    } else if (rx.dt == YSF_VW && !rx.warned) {
        rx.warned = true;
        ESP_LOGW(TAG, "%s transmite en VW: esta version solo oye DN", who);
    }
}

/* ------------------------------------------------------------ app -> red */
static struct {
    bool on, done, announcing;
    int headers;                          /* por enviar */
    int silence;                          /* tramas del aviso de sala */
    int64_t next, began;
    uint8_t ambe[5][9];
    int have;
    struct dmr_call dmr;
    struct ysf_call ysf;
} tx;
static int64_t room_at;                   /* 0: no hay que elegir sala */

static void begin(bool announcing)
{
    memset(&tx, 0, sizeof(tx));
    tx.on = true;
    tx.announcing = announcing;
    tx.next = tx.began = now;
    if (dmr) {
        uint32_t src = cfg.dmr_id > 9999999 ? cfg.dmr_id / 100 : cfg.dmr_id;
        tx.headers = HEADERS;
        dmr_begin(&tx.dmr, src, cfg.dmr_tg, cfg.dmr_id, cfg.dmr_slot,
                  link_random() | 1);
    } else {
        tx.headers = 1;
        ysf_begin(&tx.ysf, cfg.callsign, cfg.ysf_dgid);
    }
}

bool link_send(void)
{
    if (phase != ONLINE) {
        return false;
    }
    if (!tx.on) {
        begin(false);
    }
    tx.announcing = tx.done = false;      /* la voz no espera al aviso */
    room_at = 0;
    ESP_LOGI(TAG, "transmitiendo a la red");
    return true;
}

void link_send_end(void)
{
    tx.done = true;
}

bool link_sending(void)
{
    return tx.on;
}

static void send_voice(void)
{
    if (dmr) {
        dmr_voice(&tx.dmr, tx.ambe[0], out);
        put(out, DMR_PACKET);
    } else {
        uint8_t bits[5][49];
        for (int i = 0; i < 5; i++) {
            ambe_to_49(tx.ambe[i], bits[i]);
        }
        ysf_voice(&tx.ysf, bits, out);
        put(out, YSF_PACKET);
    }
    tx.have = 0;
}

static void transmit(void)
{
    int n = dmr ? 3 : 5, period = 20 * n;
    if (!tx.on || now < tx.next) {
        return;
    }
    if (tx.headers) {
        tx.headers--;
        if (dmr) {
            dmr_control(&tx.dmr, DMR_HEADER, out);
            put(out, DMR_PACKET);
        } else {
            ysf_header(&tx.ysf, out);
            put(out, YSF_PACKET);
        }
        tx.next += period;
        return;
    }
    while (tx.have < n) {
        if (tx.announcing) {
            if (!tx.silence) {
                break;
            }
            tx.silence--;
            memcpy(tx.ambe[tx.have], AMBE_SILENCE, 9);
        } else if (!link_take(tx.ambe[tx.have])) {
            break;
        }
        tx.have++;
    }
    bool ending = tx.announcing || (tx.done && !link_coming());
    if (tx.have < n && !ending && now < tx.next + period) {
        return;                           /* la voz va justa: un respiro */
    }
    if (!tx.have && ending) {
        if (dmr) {
            dmr_control(&tx.dmr, DMR_TERMINATOR, out);
            put(out, DMR_PACKET);
        } else {
            ysf_end(&tx.ysf, out);
            put(out, YSF_PACKET);
        }
        tx.on = false;
        ESP_LOGI(TAG, "fin de transmision a la red (%.1f s)",
                 (now - tx.began) / 1000.0f);
        return;
    }
    while (tx.have < n) {
        memcpy(tx.ambe[tx.have++], AMBE_SILENCE, 9);
    }
    send_voice();
    tx.next += period;
    if (tx.next < now - period) {
        tx.next = now - period;
    }
}

/* --------------------------------------------------------------- entrar */
static const char *missing(void)
{
    if (!cfg.callsign[0]) {
        return "falta poner el indicativo";
    }
    if (!dmr) {
        return cfg.ysf_server[0] ? NULL : "falta poner el reflector YSF";
    }
    return !cfg.dmr_server[0]     ? "falta poner el servidor DMR"
           : !cfg.dmr_id          ? "falta poner el ID de DMR"
           : !cfg.dmr_tg          ? "falta poner el TG"
           : !cfg.dmr_password[0] ? "falta poner la clave de DMR"
                                  : NULL;
}

static bool connect_to(uint32_t ip)
{
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_addr.s_addr = ip,
                             .sin_port = htons(dmr ? cfg.dmr_port
                                                   : cfg.ysf_port)};
    s = socket(AF_INET, SOCK_DGRAM, 0);
    return s >= 0 && fcntl(s, F_SETFL, O_NONBLOCK) == 0 &&
           connect(s, (struct sockaddr *)&to, sizeof(to)) == 0;
}

static void online(void)
{
    phase = ONLINE;
    problem[0] = 0;
    heard = now;
    if (dmr) {
        ESP_LOGI(TAG, "conectado a DMR TG %" PRIu32 " en %s", cfg.dmr_tg,
                 cfg.dmr_server);
    } else {
        ESP_LOGI(TAG, "conectado a YSF %s:%u", cfg.ysf_server, cfg.ysf_port);
    }
    room_at = !dmr && cfg.ysf_dgid ? now + ROOM_WAIT : 0;
    keepalive();
}

/* Lo que toca decir en cada paso; en DMR: ID, clave, datos y opciones */
static void say(const uint8_t *salt)
{
    at = now + (dmr ? 5000 : 3000);
    if (!dmr) {
        put(out, ysf_tag("YSFP"));
    } else if (step == 0) {
        put(out, tagged("RPTL", "", 0));
    } else if (step == 1) {
        uint8_t text[4 + sizeof(cfg.dmr_password)], hash[32];
        size_t n = strlen(cfg.dmr_password);
        memcpy(text, salt, 4);
        memcpy(text + 4, cfg.dmr_password, n);
        link_sha256(text, 4 + n, hash);
        put(out, tagged("RPTK", hash, 32));
    } else if (step == 2) {
        char where[21];
        snprintf(where, sizeof(where), "BT-Gateway TG%" PRIu32, cfg.dmr_tg);
        dmr_login(out, cfg.dmr_id, cfg.callsign, where);
        put(out, DMR_LOGIN);
    } else {
        char options[128];
        snprintf(options, sizeof(options), "%s", cfg.dmr_options);
        if (!strcmp(options, "auto")) {
            snprintf(options, sizeof(options), "TS%u=%" PRIu32 ";",
                     cfg.dmr_slot, cfg.dmr_tg);
        }
        if (!options[0] || !strcmp(options, "no")) {
            online();
            return;
        }
        put(out, tagged("RPTO", options, strlen(options)));
    }
}

static void login_in(const uint8_t *p, size_t n)
{
    static const char *const REFUSED[] = {
        "el servidor rechazo el ID", "el servidor rechazo la clave",
        "el servidor rechazo los datos", "el servidor rechazo las opciones"};
    if (!dmr) {
        if (!memcmp(p, "YSFP", 4)) {
            online();
        }
    } else if (!memcmp(p, "RPTACK", 6) && n >= 10) {
        if (step == 3) {
            online();
        } else {
            step++;
            say(p + 6);
        }
    } else if (!memcmp(p, "MSTNAK", 6) || !memcmp(p, "MSTCL", 5)) {
        lost(REFUSED[step]);
    }
}

static void silence_while_login(void)
{
    if (dmr && step == 3) {               /* hay servidores sin opciones */
        online();
    } else if (!dmr && ++tries < 3) {
        say(NULL);
    } else {
        lost("el servidor no responde");
    }
}

/* ---------------------------------------------------------------- fuera */
void link_stop(void)
{
    if (phase == ONLINE) {
        if (tx.on) {                      /* no dejar la voz abierta */
            tx.headers = tx.have = 0;
            if (dmr) {
                dmr_control(&tx.dmr, DMR_TERMINATOR, out);
                put(out, DMR_PACKET);
            } else {
                ysf_end(&tx.ysf, out);
                put(out, YSF_PACKET);
            }
        }
        put(out, dmr ? tagged("RPTCL", "", 0) : ysf_tag("YSFU"));
    }
    if (s >= 0) {
        close(s);
        s = -1;
    }
    tx.on = false;
    talk_end();
    phase = OFF;
}

void link_start(const struct settings *settings)
{
    link_stop();
    cfg = *settings;
    dmr = cfg.mode == MODE_DMR;
    snprintf(problem, sizeof(problem), "conectando");
    if (cfg.mode != MODE_ECHO) {
        phase = WAITING;
        at = now;
    }
}

void link_get(struct link_status *o)
{
    memset(o, 0, sizeof(*o));
    o->online = phase == ONLINE;
    o->sending = tx.on;
    o->announcing = tx.on && tx.announcing;
    snprintf(o->problem, sizeof(o->problem), "%s",
             phase == ONLINE || phase == OFF ? "" : problem);
    snprintf(o->talker, sizeof(o->talker), "%s", rx.who);
}

void link_tick(int64_t ms)
{
    uint32_t ip;
    now = ms;
    if (phase == WAITING && now >= at) {
        const char *need = missing();
        if (need) {
            lost(need);
        } else {
            phase = RESOLVING;
            at = now + 20000;
        }
    }
    if (phase == RESOLVING) {
        int found = link_resolve(dmr ? cfg.dmr_server : cfg.ysf_server, &ip);
        if (found < 0 || (!found && now > at)) {
            lost("no se encuentra el servidor (nombre o Internet)");
        } else if (found > 0) {
            if (!connect_to(ip)) {
                lost("no se pudo abrir la conexion");
                return;
            }
            phase = LOGIN;
            step = tries = 0;
            say(NULL);
        }
    }
    for (int i = 0; i < 8 && s >= 0 && phase >= LOGIN; i++) {
        ssize_t n = recv(s, in, sizeof(in) - 1, 0);
        if (n < 0) {
            break;                        /* nada, o el equipo no escucha */
        }
        memset(in + n, 0, n < 16 ? 16 - n : 1);
        if (phase == LOGIN) {
            login_in(in, n);
        } else if (dmr) {
            dmr_in(in, n);
        } else {
            ysf_in(in, n);
        }
    }
    if (phase == LOGIN && now >= at) {
        silence_while_login();
    }
    if (rx.on && (now - rx.last > MAX_TALK_GAP || phase != ONLINE)) {
        talk_end();
    }
    if (phase != ONLINE) {
        if (tx.on) {
            tx.on = false;
            ESP_LOGW(TAG, "transmision cortada: no hay conexion");
        }
        return;
    }
    if (now - heard > SILENT_FOR) {
        lost("se perdio la conexion con el servidor");
        return;
    }
    if (now - pinged >= PING) {
        keepalive();
    }
    if (room_at && now >= room_at && !tx.on) {
        /* el reflector asigna la sala por el DG-ID de lo que se transmite */
        ESP_LOGI(TAG, "eligiendo la sala DG-ID %u", cfg.ysf_dgid);
        room_at = 0;
        begin(true);
        tx.silence = ROOM_FRAMES;
    }
    transmit();
}
