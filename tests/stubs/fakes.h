/* Lo minimo de ESP-IDF que usa main.c, para probarlo en un PC. */
#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

int64_t esp_timer_get_time(void);
int gpio_get_level(int pin);
#define gpio_set_level(pin, on) ((void)(on))
#define GPIO_NUM_0 0
#define GPIO_NUM_2 2
#define GPIO_MODE_INPUT 1
#define GPIO_MODE_OUTPUT 2
#define GPIO_PULLUP_ENABLE 1
typedef struct {
    uint64_t pin_bit_mask;
    int mode, pull_up_en;
} gpio_config_t;
#define gpio_config(c) ((void)(c), 0)

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_NVS_NO_FREE_PAGES 1
#define ESP_ERR_NVS_NEW_VERSION_FOUND 2
#define ESP_ERROR_CHECK(x) ((void)(x))
#define nvs_flash_init() 0
#define nvs_flash_erase() 0
struct app_desc {
    char version[8];
};
#define esp_app_get_description() (&(struct app_desc){"prueba"})
#define esp_get_free_heap_size() 100000
#define esp_get_minimum_free_heap_size() 100000
#define heap_caps_malloc(n, caps) malloc(n)
#define MALLOC_CAP_8BIT 0

typedef struct stream *StreamBufferHandle_t;
StreamBufferHandle_t xStreamBufferCreate(size_t size, size_t trigger);
size_t xStreamBufferSend(StreamBufferHandle_t s, const void *p, size_t n, int w);
size_t xStreamBufferReceive(StreamBufferHandle_t s, void *p, size_t n, int w);
size_t xStreamBufferBytesAvailable(StreamBufferHandle_t s);
#define configASSERT assert
#define pdMS_TO_TICKS(ms) (ms)
void vTaskDelay(int ms);
#define xTaskCreatePinnedToCore(f, name, stack, arg, prio, h, core) f(arg)
