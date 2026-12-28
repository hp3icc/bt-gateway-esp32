#include <string.h>

#include "audio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "voice.h"

#define MAX_SECONDS 8

static uint8_t *memory;
static volatile size_t stored, played;
static size_t capacity;

bool voice_ready(void)
{
    return memory;
}

void voice_begin(void)
{
    /* con la memoria que sobre: Bluetooth necesita un margen */
    for (capacity = MAX_SECONDS * RATE; capacity > RATE; capacity -= RATE / 2) {
        if (esp_get_free_heap_size() > capacity + 40000 &&
            (memory = heap_caps_malloc(capacity, MALLOC_CAP_8BIT))) {
            ESP_LOGI("voz", "graba hasta %.1f s", (float)capacity / RATE);
            return;
        }
    }
    ESP_LOGE("voz", "no queda memoria para grabar");
}

void voice_tick(void) {}
void voice_status(void) {}

void voice_clear(void)
{
    stored = played = 0;
}

bool voice_record(const int16_t *x)
{
    for (int i = 0; i < FRAME && stored < capacity; i++) {
        memory[stored] = ulaw_encode(x[i]);
        stored++;
    }
    return stored < capacity;
}

float voice_recorded(void)
{
    return (float)stored / RATE;
}

void voice_replay(void)
{
    played = 0;
}

void voice_mic(int16_t *x, int n)
{
    size_t at = played, left = stored - at;
    for (int i = 0; i < n; i++) {
        x[i] = (size_t)i < left ? ulaw_decode(memory[at + i]) : 0;
    }
    played = at + ((size_t)n < left ? (size_t)n : left);
}

bool voice_played(void)
{
    return played >= stored;
}
