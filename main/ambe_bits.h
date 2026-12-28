/* La misma voz AMBE+2 en sus dos envoltorios: 72 bits con correccion (DMR y
 * el AMBE3000) y 49 bits sueltos (YSF DN). No se vuelve a codificar nada. */
#pragma once
#include <stdint.h>

uint32_t golay24(uint32_t value);         /* 12 bits -> 24 */
int golay24_fix(uint32_t word);           /* hasta 3 errores; -1: no se puede */

void ambe_to_49(const uint8_t *ambe9, uint8_t *bits49);
void ambe_from_49(const uint8_t *bits49, uint8_t *ambe9);

extern const uint8_t AMBE_SILENCE[9];
