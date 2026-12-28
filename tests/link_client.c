/* Usa link.c como lo haria la placa; lo maneja tests/test_link.py.
 * Ordenes por la entrada: habla N (tramas de 20 ms), duda N, fin. */
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <openssl/sha.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "link.h"

static int64_t ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static uint8_t valid[200][9], sent[9000][9], heard[9000][9];
static int nvalid, made, taken, got;

void test_log(char level, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    printf("%c ", level);
    vprintf(fmt, a);
    puts("");
    va_end(a);
}
int link_resolve(const char *host, uint32_t *ip)
{
    struct hostent *h = gethostbyname(host);
    if (!h) {
        return -1;
    }
    memcpy(ip, h->h_addr, 4);
    return 1;
}
uint32_t link_random(void) { return rand(); }
void link_sha256(const uint8_t *d, size_t n, uint8_t o[32]) { SHA256(d, n, o); }
bool link_take(uint8_t *a)
{
    if (taken == made) {
        return false;
    }
    memcpy(a, sent[taken++], 9);
    return true;
}
bool link_coming(void) { return taken != made; }
bool link_voice(const uint8_t *a)
{
    memcpy(heard[got++], a, 9);
    return true;
}
void link_voice_end(void)
{
    int same = 0;
    while (same < got && same < made && !memcmp(heard[same], sent[same], 9)) {
        same++;
    }
    printf("OIDO %d tramas, %d iguales de %d\n", got, same, made);
    got = 0;
}

int main(int argc, char **argv)
{
    struct settings s;
    settings_defaults(&s);
    FILE *f = fopen(argv[1], "r");
    char line[2000], a[40], b[40];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "ambe %39s %39s", a, b) == 2) {
            for (int i = 0; i < 9; i++) {
                sscanf(b + 2 * i, "%2hhx", &valid[nvalid][i]);
            }
            nvalid++;
        }
    }
    for (int i = 2; i + 1 < argc; i += 2) {
        const char *bad = settings_set(&s, argv[i], argv[i + 1]);
        if (bad) {
            printf("MAL %s: %s\n", argv[i], bad);
            return 1;
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    fcntl(0, F_SETFL, O_NONBLOCK);
    link_start(&s);
    int left = 0, pause_at = -1, was = -1;
    int64_t next = 0;
    for (;; usleep(5000)) {
        int64_t now = ms();
        ssize_t n = read(0, line, sizeof(line) - 1);
        if (n > 0) {
            line[n] = 0;
            if (!strncmp(line, "fin", 3)) {
                break;
            }
            made = taken = 0;
            pause_at = -1;
            if (sscanf(line, "duda %d", &left) == 1) {
                pause_at = left / 2;
            } else {
                sscanf(line, "habla %d", &left);
            }
            printf("PERMISO %d\n", link_send());
            next = now;
        }
        while (left && now >= next) {
            memcpy(sent[made], valid[(made * 7 + made / 50) % nvalid], 9);
            made++;
            next += 20;
            if (made == pause_at) {
                next += 700;              /* la app se atasca */
            }
            if (!--left) {
                link_send_end();
            }
        }
        link_tick(now);
        struct link_status st;
        link_get(&st);
        if (st.online != was) {
            was = st.online;
            printf("EN LINEA %d %s\n", was, st.problem);
        }
    }
    link_stop();
    return 0;
}
