#include "store.h"

#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"

static const char *TAG = "ajustes";

/* Cada ajuste por su nombre: asi una version nueva conserva los de antes */
void store_load(struct settings *s)
{
    static const char LETTERS[] = "abcdefghjkmnpqrstuvwxyz23456789";
    nvs_handle_t h;
    char value[SETTING_MAX];
    settings_defaults(s);
    if (nvs_open("ajustes", NVS_READONLY, &h) == ESP_OK) {
        for (int i = 0; SETTING_KEYS[i]; i++) {
            size_t n = sizeof(value);
            if (nvs_get_str(h, SETTING_KEYS[i], value, &n) == ESP_OK) {
                settings_set(s, SETTING_KEYS[i], value);
            }
        }
        nvs_close(h);
    }
    if (!s->web_password[0]) {
        for (int i = 0; i < 10; i++) {
            s->web_password[i] =
                LETTERS[esp_random() % (sizeof(LETTERS) - 1)];
        }
        store_save(s);
    }
}

bool store_save(const struct settings *s)
{
    nvs_handle_t h;
    char value[SETTING_MAX];
    esp_err_t err = nvs_open("ajustes", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        for (int i = 0; SETTING_KEYS[i] && err == ESP_OK; i++) {
            settings_get(s, SETTING_KEYS[i], value);
            err = nvs_set_str(h, SETTING_KEYS[i], value);
        }
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no se pudieron guardar (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}
