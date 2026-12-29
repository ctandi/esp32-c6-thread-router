// SPDX-License-Identifier: MPL-2.0
#include "settings.h"
#include "board_logic.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"

static const char *TAG = "settings";
static const char *NS = SETTINGS_NAMESPACE;
static const char *KEY_BOARD = SETTINGS_KEY_BOARD;
static const char *KEY_BOARD_FILE = SETTINGS_KEY_BOARD_FILE;

static settings_t s_settings;
static SemaphoreHandle_t s_lock;

typedef enum { T_STR, T_U8, T_I8, T_BOOL } field_type_t;
typedef struct {
    const char *key;
    field_type_t type;
    size_t offset;
    size_t size;
} field_t;

#define F(key_, type_, member_) { key_, type_, offsetof(settings_t, member_), sizeof(((settings_t *)0)->member_) }

static const field_t FIELDS[] = {
    F("name", T_STR, name),
    F(SETTINGS_KEY_WIFI_NAME, T_STR, wifi_ssid),
    F("wifi_pass", T_STR, wifi_pass),
    F(SETTINGS_KEY_BOARD, T_U8, board),
    F(SETTINGS_KEY_ANTENNA, T_BOOL, external_antenna),
    F("radio_mode", T_U8, radio_mode),
    F("chan_auto", T_BOOL, channel_auto),
    F("cca_thr", T_I8, cca_threshold),
    F("mqtt_on", T_BOOL, mqtt_enabled),
    F("mqtt_url", T_STR, mqtt_url),
    F("mqtt_user", T_STR, mqtt_user),
    F("mqtt_pass", T_STR, mqtt_pass),
    F("mqtt_force", T_BOOL, mqtt_force_discovery),
    F("upd_check", T_BOOL, update_check),
    F("upd_auto", T_BOOL, update_auto),
    F("upd_beta", T_BOOL, update_beta),
    F("upd_url", T_STR, update_url),
    F("extra_host", T_STR, extra_host),
    F("force_setup", T_BOOL, force_setup),
};

#define FIELD_COUNT (sizeof(FIELDS) / sizeof(FIELDS[0]))

static void set_defaults(settings_t *s)
{
    memset(s, 0, sizeof(*s));
    strlcpy(s->name, "Thread Router", sizeof(s->name));
    s->board = 1;  // unknown: no pins driven, until board_choose() decides
    s->radio_mode = RADIO_BALANCED;
    s->cca_threshold = -75;
    s->update_check = true;
    // A pre-release build follows the beta channel.
    s->update_beta = strchr(esp_app_get_description()->version, '-') != NULL;
}

static void load(nvs_handle_t h)
{
    for (size_t i = 0; i < FIELD_COUNT; i++) {
        const field_t *f = &FIELDS[i];
        void *p = (char *)&s_settings + f->offset;
        if (f->type == T_STR) {
            size_t len = f->size;
            char tmp[160];
            if (len <= sizeof(tmp) && nvs_get_str(h, f->key, tmp, &len) == ESP_OK) {
                memcpy(p, tmp, len);
            }
        } else if (f->type == T_I8) {
            int8_t v;
            if (nvs_get_i8(h, f->key, &v) == ESP_OK) {
                *(int8_t *)p = v;
            }
        } else {
            uint8_t v;
            if (nvs_get_u8(h, f->key, &v) == ESP_OK) {
                if (f->type == T_BOOL) {
                    *(bool *)p = v != 0;
                } else {
                    *(uint8_t *)p = v;
                }
            }
        }
    }
}

esp_err_t settings_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Settings storage is unusable, erasing it");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(err, TAG, "nvs init");
    set_defaults(&s_settings);
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        load(h);
        nvs_close(h);
    }
    return ESP_OK;
}

void settings_get(settings_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_settings;
    xSemaphoreGive(s_lock);
}

esp_err_t settings_save(const settings_t *in)
{
    nvs_handle_t h;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        for (size_t i = 0; i < FIELD_COUNT && err == ESP_OK; i++) {
            const field_t *f = &FIELDS[i];
            const void *p = (const char *)in + f->offset;
            const void *old = (const char *)&s_settings + f->offset;
            bool same = f->type == T_STR ? strncmp(p, old, f->size) == 0 : memcmp(p, old, f->size) == 0;
            if (same) {
                continue;
            }
            if (f->type == T_STR) {
                err = nvs_set_str(h, f->key, p);
            } else if (f->type == T_I8) {
                err = nvs_set_i8(h, f->key, *(const int8_t *)p);
            } else {
                err = nvs_set_u8(h, f->key, *(const uint8_t *)p);
            }
        }
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        if (err == ESP_OK) {
            s_settings = *in;
        }
        nvs_close(h);
    }
    xSemaphoreGive(s_lock);
    return err;
}

void settings_get_board(int *stored, int *applied)
{
    *stored = -1;
    *applied = -1;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint8_t v;
    if (nvs_get_u8(h, KEY_BOARD, &v) == ESP_OK) {
        *stored = v;
    }
    if (nvs_get_u8(h, KEY_BOARD_FILE, &v) == ESP_OK) {
        *applied = v;
    }
    nvs_close(h);
}

esp_err_t settings_set_board(uint8_t board, int applied)
{
    nvs_handle_t h;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_u8(h, KEY_BOARD, board);
        if (err == ESP_OK && applied >= 0) {
            err = nvs_set_u8(h, KEY_BOARD_FILE, (uint8_t)applied);
        }
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    // Use it now even if it could not be stored.
    s_settings.board = board;
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t settings_get_blob(const char *key, void *buf, size_t *len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &h);
    if (err == ESP_OK) {
        err = nvs_get_blob(h, key, buf, len);
        nvs_close(h);
    }
    return err;
}

esp_err_t settings_set_blob(const char *key, const void *buf, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, key, buf, len);
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    return err;
}

esp_err_t settings_erase_key(const char *key)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_erase_key(h, key);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        } else if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    return err;
}

esp_err_t settings_factory_reset(void)
{
    int board, applied;
    settings_get_board(&board, &applied);
    // The whole partition also holds the Thread network and the Wi-Fi driver data.
    nvs_flash_deinit();
    esp_err_t err = nvs_flash_erase();
    if (err == ESP_OK && board >= 0 && nvs_flash_init() == ESP_OK) {
        err = settings_set_board((uint8_t)board, applied);
        // Closed again, so that nothing else is stored before the restart.
        nvs_flash_deinit();
    }
    return err;
}
