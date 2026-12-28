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
int nvs_flash_erase(void);
void nvs_flash_deinit(void);
void esp_restart(void);
#define ESP_ERROR_CHECK_WITHOUT_ABORT(x) ((void)(x))
#define ESP_LOG_NONE 0
#define ESP_LOG_ERROR 1
#define esp_log_level_set(tag, level)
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
#define GPIO_NUM_4 4
#define GPIO_NUM_5 5
#define GPIO_NUM_12 12
#define GPIO_NUM_16 16
#define GPIO_NUM_17 17
#define GPIO_NUM_18 18
#define GPIO_NUM_19 19
#define GPIO_NUM_21 21
#define GPIO_NUM_23 23
#define GPIO_NUM_27 27
#define GPIO_NUM_32 32
#define GPIO_NUM_33 33
void xStreamBufferReset(StreamBufferHandle_t s);

/* el puerto serie del AMBE3000: lo atiende la prueba */
#define UART_NUM_2 2
#define UART_PIN_NO_CHANGE -1
#define UART_DATA_8_BITS 0
#define UART_PARITY_DISABLE 0
#define UART_STOP_BITS_1 0
#define UART_HW_FLOWCTRL_DISABLE 0
#define UART_SCLK_DEFAULT 0
typedef struct {
    int baud_rate, data_bits, parity, stop_bits, flow_ctrl, source_clk;
} uart_config_t;
#define uart_driver_install(p, rx, tx, q, h, f) 0
#define uart_param_config(p, c) ((void)(c), 0)
#define uart_set_pin(p, tx, rx, rts, cts) 0
int uart_write_bytes(int port, const void *data, size_t n);
int uart_read_bytes(int port, void *data, size_t n, int wait);
