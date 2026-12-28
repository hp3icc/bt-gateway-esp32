/* Paquetes del AMBE3000. No toca el hardware: solo arma y reconoce bytes. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DV3K_MAX 360
#define DV3K_SAMPLES 160                  /* 20 ms a 8 kHz */
#define DV3K_BYTES 9                      /* 72 bits: DMR, con su correccion */

enum { DV3K_CONTROL = 0, DV3K_CHANNEL = 1, DV3K_SPEECH = 2 };

/* devuelven la longitud */
size_t dv3k_control(uint8_t *out, const uint8_t *fields, size_t n);
size_t dv3k_speech(uint8_t *out, const int16_t *pcm);
size_t dv3k_channel(uint8_t *out, const uint8_t *ambe);

extern const uint8_t DV3K_NO_PARITY[8];   /* paquete entero */
extern const uint8_t DV3K_RATE_DMR[13];   /* campo */

struct dv3k {
    uint8_t buf[DV3K_MAX];
    size_t n;
};
/* Mete un byte; devuelve la longitud cuando completa un paquete, si no 0.
 * El paquete queda en buf hasta el siguiente byte. */
size_t dv3k_byte(struct dv3k *d, uint8_t b);

/* Sacan los datos de un paquete completo; false si no los trae. */
bool dv3k_get_speech(const uint8_t *pkt, size_t n, int16_t *pcm);
bool dv3k_get_channel(const uint8_t *pkt, size_t n, uint8_t *ambe);
