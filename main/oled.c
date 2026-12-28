#include "oled.h"

#include <string.h>

#include "board.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gateway.h"
#include "screen.h"

#define DIM_AFTER 300                     /* s sin voz: menos brillo */

static const char *TAG = "pantalla";
static i2c_master_dev_handle_t dev;
static int offset;                        /* la SH1106 tiene 132 columnas */

#if CONFIG_SIMULATOR                      /* fingida: la tarea si se prueba */
#define i2c_master_transmit(d, data, n, ms) ((void)(d), (void)(data), ESP_OK)
#endif

static bool command(const uint8_t *c, size_t n)
{
    uint8_t out[32] = {0x00};
    memcpy(out + 1, c, n);
    return i2c_master_transmit(dev, out, n + 1, 50) == ESP_OK;
}

static bool turn(bool rotated)
{
    uint8_t c[] = {rotated ? 0xA0 : 0xA1, rotated ? 0xC0 : 0xC8};
    return command(c, sizeof(c));
}

static bool begin(void)
{
#if CONFIG_SIMULATOR
    return true;
#endif
    static const uint8_t INIT[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
        0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6};
    static const uint8_t PAGE_MODE[] = {0x20, 0x02};
    i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0, .sda_io_num = OLED_SDA, .scl_io_num = OLED_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true};
    i2c_master_bus_handle_t bus;
    if (i2c_new_master_bus(&bus_config, &bus) != ESP_OK) {
        return false;
    }
    uint16_t address = 0;
    for (uint16_t a = 0x3C; a <= 0x3D && !address; a++) {
        if (i2c_master_probe(bus, a, 50) == ESP_OK) {
            address = a;
        }
    }
    i2c_device_config_t config = {.dev_addr_length = I2C_ADDR_BIT_LEN_7,
                                  .device_address = address,
                                  .scl_speed_hz = 400000};
    if (!address || i2c_master_bus_add_device(bus, &config, &dev) != ESP_OK) {
        i2c_del_master_bus(bus);
        return false;
    }
    /* el numero de modelo distingue las dos: 3, 4, 6 o 7 es SSD1306 */
    uint8_t ask = 0x00, id = 0;
    i2c_master_transmit_receive(dev, &ask, 1, &id, 1, 50);
    id &= 0x0F;
    bool ssd1306 = id == 3 || id == 4 || id == 6 || id == 7;
    offset = ssd1306 ? 0 : 2;
    ESP_LOGI(TAG, "%s en 0x%x", ssd1306 ? "SSD1306" : "SH1106", address);
    return command(INIT, sizeof(INIT)) &&
           (!ssd1306 || command(PAGE_MODE, sizeof(PAGE_MODE)));
}

static bool send_page(int page, const uint8_t *data)
{
    uint8_t out[1 + SCREEN_W] = {0x40};
    uint8_t at[] = {0xB0 | page, offset & 15, 0x10 | offset >> 4};
    memcpy(out + 1, data, SCREEN_W);
    return command(at, sizeof(at)) &&
           i2c_master_transmit(dev, out, sizeof(out), 50) == ESP_OK;
}

static void show(void *arg)
{
    static uint8_t now[SCREEN_PAGES][SCREEN_W], last[SCREEN_PAGES][SCREEN_W];
    bool first = true, dim = false, rotated = false;
    int busy_at = 0, fails = 0;
    for (;; vTaskDelay(pdMS_TO_TICKS(200))) {
        struct gateway_status g;
        int seconds = esp_timer_get_time() / 1000000;
        gateway_get(&g);
        screen_draw(now, &g, seconds);
        if (first || g.rotated != rotated) {
            rotated = g.rotated;
            turn(rotated);
            first = true;                 /* repintar entera */
        }
        bool ok = true;
        for (int p = 0; p < SCREEN_PAGES && ok; p++) {
            if (first || memcmp(now[p], last[p], SCREEN_W)) {
                ok = send_page(p, now[p]);
            }
        }
        if (first) {
            command((const uint8_t[]){0xAF}, 1);
        }
        memcpy(last, now, sizeof(last));
        first = !ok;                      /* un fallo: otra vez, entera */
        fails = ok ? 0 : fails + 1;
        if (fails == 25) {
            ESP_LOGW(TAG, "dejo de responder");
        }
        if (strcmp(g.state, "libre") || g.reset_in) {
            busy_at = seconds;
        }
        if (dim != (seconds - busy_at > DIM_AFTER)) {
            dim = !dim;
            command((const uint8_t[]){0x81, dim ? 0x01 : 0xCF}, 2);
        }
    }
}

void oled_start(void)
{
    if (begin()) {
        xTaskCreatePinnedToCore(show, "pantalla", 3584, NULL, 2, NULL, 1);
    } else {
        ESP_LOGI(TAG, "no hay pantalla");
    }
}
