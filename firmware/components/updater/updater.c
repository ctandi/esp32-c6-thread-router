// SPDX-License-Identifier: MPL-2.0
#include "updater.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "mbedtls/sha256.h"
#include "events.h"
#include "hex.h"
#include "net_wifi.h"
#include "settings.h"
#include "thread_br.h"

static const char *TAG = "updater";

#define DEFAULT_URL "https://ctandi.github.io/esp32-c6-thread-router/update"
#define FIRST_CHECK_S 120
#define CHECK_EVERY_S (24 * 60 * 60)
#define MANIFEST_MAX 2048

typedef struct {
    char version[32];
    char url[256];
    char sha256[65];
    char notes[300];
    int size;
} manifest_t;

static SemaphoreHandle_t s_lock;  // protects s_status
static SemaphoreHandle_t s_busy;  // one check, download or upload at a time
static update_status_t s_status;
static manifest_t s_manifest;
static bool (*s_web_ok)(void);
static esp_ota_handle_t s_upload;
static const esp_partition_t *s_upload_partition;
static size_t s_upload_length;

static uint32_t uptime_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

static void set_state(update_state_t state, const char *error)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_status.state = state;
    if (state == UPDATE_CHECKING) {
        s_status.progress = 0;  // or the previous attempt's figure stays visible
    }
    snprintf(s_status.error, sizeof(s_status.error), "%s", error ? error : "");
    xSemaphoreGive(s_lock);
    if (error) {
        events_add("Update failed: %s", error);
    }
}

void updater_get_status(update_status_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_status;
    xSemaphoreGive(s_lock);
}

static bool same_project(const esp_app_desc_t *other)
{
    return strncmp(other->project_name, esp_app_get_description()->project_name, sizeof(other->project_name)) == 0;
}

static void base_url(char *out, size_t size, bool *beta)
{
    static settings_t s;
    settings_get(&s);
    snprintf(out, size, "%s", s.update_url[0] ? s.update_url : DEFAULT_URL);
    *beta = s.update_beta;
}

static bool read_manifest_text(const char *url, char *out, size_t size)
{
    esp_http_client_config_t config = {.url = url, .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 15000};
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return false;
    }
    bool ok = false;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        esp_http_client_fetch_headers(client);
        if (esp_http_client_get_status_code(client) == 200) {
            int got = esp_http_client_read_response(client, out, size - 1);
            if (got > 0) {
                out[got] = 0;
                ok = true;
            }
        }
    }
    esp_http_client_cleanup(client);
    return ok;
}

static const char *fetch_manifest(manifest_t *m)
{
    char base[sizeof(((settings_t *)0)->update_url)], url[256];
    bool beta;
    base_url(base, sizeof(base), &beta);
    snprintf(url, sizeof(url), "%s/%s.json", base, beta ? "beta" : "stable");
    char *text = malloc(MANIFEST_MAX);
    if (!text) {
        return "Out of memory.";
    }
    const char *error = NULL;
    cJSON *json = NULL;
    if (!read_manifest_text(url, text, MANIFEST_MAX)) {
        error = "The update list could not be loaded.";
    } else if (!(json = cJSON_Parse(text))) {
        error = "The update list is damaged.";
    } else {
        const cJSON *version = cJSON_GetObjectItem(json, "version");
        const cJSON *file = cJSON_GetObjectItem(json, "url");
        const cJSON *sha = cJSON_GetObjectItem(json, "sha256");
        const cJSON *size = cJSON_GetObjectItem(json, "size");
        const cJSON *notes = cJSON_GetObjectItem(json, "notes");
        memset(m, 0, sizeof(*m));
        if (!cJSON_IsString(version) || !version_is_valid(version->valuestring) || !cJSON_IsString(file) ||
            !cJSON_IsString(sha) || strlen(sha->valuestring) != 64 || !cJSON_IsNumber(size)) {
            error = "The update list is incomplete.";
        } else {
            snprintf(m->version, sizeof(m->version), "%s", version->valuestring);
            snprintf(m->sha256, sizeof(m->sha256), "%s", sha->valuestring);
            m->size = size->valueint;
            if (cJSON_IsString(notes)) {
                snprintf(m->notes, sizeof(m->notes), "%s", notes->valuestring);
            }
            if (strstr(file->valuestring, "://")) {
                snprintf(m->url, sizeof(m->url), "%s", file->valuestring);
            } else {
                snprintf(m->url, sizeof(m->url), "%s/%s", base, file->valuestring);
            }
        }
    }
    cJSON_Delete(json);
    free(text);
    return error;
}

// Call with s_busy held.
static bool check_now(void)
{
    set_state(UPDATE_CHECKING, NULL);
    const char *error = fetch_manifest(&s_manifest);
    if (error) {
        set_state(UPDATE_FAILED, error);
        return false;
    }
    bool newer = version_compare(s_manifest.version, esp_app_get_description()->version) > 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_status.checked = true;
    s_status.available = newer;
    s_status.last_check_s = uptime_s();
    snprintf(s_status.latest, sizeof(s_status.latest), "%s", s_manifest.version);
    snprintf(s_status.notes, sizeof(s_status.notes), "%s", newer ? s_manifest.notes : "");
    xSemaphoreGive(s_lock);
    set_state(UPDATE_IDLE, NULL);
    return true;
}

static bool sha_matches(const esp_partition_t *partition, int length, const char *expected)
{
    uint8_t *buffer = malloc(2048), hash[32];
    if (!buffer) {
        return false;
    }
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    bool ok = true;
    for (int offset = 0; offset < length && ok; offset += 2048) {
        int n = length - offset < 2048 ? length - offset : 2048;
        ok = esp_partition_read(partition, offset, buffer, n) == ESP_OK;
        mbedtls_sha256_update(&sha, buffer, n);
    }
    mbedtls_sha256_finish(&sha, hash);
    mbedtls_sha256_free(&sha);
    free(buffer);
    char text[65];
    hex_encode(hash, sizeof(hash), text);
    return ok && strcasecmp(text, expected) == 0;
}

// Only the parts that get written are erased, so the signature of an earlier attempt can still
// sit behind the new data, and a file without one would pass with it. Erase that block.
static esp_err_t erase_behind(const esp_partition_t *partition, size_t length)
{
    size_t block = partition->erase_size;
    size_t offset = (length + block - 1) / block * block;
    return offset < partition->size ? esp_partition_erase_range(partition, offset, block) : ESP_OK;
}

static const char *download(const manifest_t *m)
{
    const esp_partition_t *partition = esp_ota_get_next_update_partition(NULL);
    if (!partition || m->size <= 0 || (size_t)m->size > partition->size) {
        return "The new firmware does not fit.";
    }
    esp_http_client_config_t http = {
        .url = m->url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .keep_alive_enable = true,
        .buffer_size = 2048,
    };
    esp_https_ota_config_t config = {.http_config = &http};
    esp_https_ota_handle_t ota = NULL;
    if (esp_https_ota_begin(&config, &ota) != ESP_OK) {
        return "The download could not be started.";
    }
    const char *error = NULL;
    esp_app_desc_t description;
    if (esp_https_ota_get_img_desc(ota, &description) != ESP_OK || !same_project(&description)) {
        error = "This is not a firmware for this router.";
    } else if (strncmp(description.version, m->version, sizeof(description.version)) != 0) {
        // The list is not signed. Without this an old release could be offered as a new one.
        error = "The firmware is not the version the update list names.";
    }
    while (!error) {
        esp_err_t err = esp_https_ota_perform(ota);
        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            if (err != ESP_OK) {
                error = "The download failed.";
            }
            break;
        }
        int progress = (int)((int64_t)esp_https_ota_get_image_len_read(ota) * 100 / m->size);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_status.progress = progress > 100 ? 100 : progress;
        xSemaphoreGive(s_lock);
        // Slow on purpose: a fast download would crowd out Thread.
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (!error && (!esp_https_ota_is_complete_data_received(ota) ||
                   esp_https_ota_get_image_len_read(ota) != m->size)) {
        error = "The download is incomplete.";
    }
    if (!error && !sha_matches(partition, m->size, m->sha256)) {
        error = "The checksum does not match.";
    }
    if (!error && erase_behind(partition, m->size) != ESP_OK) {
        error = "The flash memory could not be written.";
    }
    if (error) {
        esp_https_ota_abort(ota);
        return error;
    }
    // Checks the signature before the new firmware is selected.
    esp_err_t err = esp_https_ota_finish(ota);
    if (err == ESP_ERR_OTA_VALIDATE_FAILED) {
        return "The signature does not match. The firmware was not installed.";
    }
    return err == ESP_OK ? NULL : "The new firmware could not be selected.";
}

static void restart_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(3000));
    esp_restart();
}

static void install_task(void *arg)
{
    if (check_now() && s_status.available) {
        events_add("Downloading version %s", s_manifest.version);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_status.state = UPDATE_DOWNLOADING;
        s_status.progress = 0;
        xSemaphoreGive(s_lock);
        const char *error = download(&s_manifest);
        if (error) {
            set_state(UPDATE_FAILED, error);
        } else {
            events_add("Version %s installed, restarting", s_manifest.version);
            set_state(UPDATE_RESTARTING, NULL);
            restart_task(NULL);
        }
    }
    xSemaphoreGive(s_busy);
    vTaskDelete(NULL);
}

static void check_task(void *arg)
{
    check_now();
    xSemaphoreGive(s_busy);
    vTaskDelete(NULL);
}

static esp_err_t start(TaskFunction_t task, const char *name)
{
    if (s_status.testing || xSemaphoreTake(s_busy, 0) != pdTRUE) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreate(task, name, 8192, NULL, 3, NULL) != pdPASS) {
        xSemaphoreGive(s_busy);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t updater_check(void)
{
    return start(check_task, "update_check");
}

esp_err_t updater_install(void)
{
    return start(install_task, "update_install");
}

esp_err_t updater_upload_begin(size_t size)
{
    s_upload_partition = esp_ota_get_next_update_partition(NULL);
    if (!s_upload_partition || size == 0 || size > s_upload_partition->size) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (s_status.testing || xSemaphoreTake(s_busy, 0) != pdTRUE) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = esp_ota_begin(s_upload_partition, OTA_WITH_SEQUENTIAL_WRITES, &s_upload);
    if (err != ESP_OK) {
        xSemaphoreGive(s_busy);
    } else {
        s_upload_length = 0;
        set_state(UPDATE_DOWNLOADING, NULL);
    }
    return err;
}

esp_err_t updater_upload_write(const void *data, size_t length)
{
    esp_err_t err = esp_ota_write(s_upload, data, length);
    if (err == ESP_OK) {
        s_upload_length += length;
    }
    return err;
}

esp_err_t updater_upload_finish(void)
{
    // esp_ota_end checks the checksum and the signature.
    esp_err_t err = erase_behind(s_upload_partition, s_upload_length);
    if (err == ESP_OK) {
        err = esp_ota_end(s_upload);
    } else {
        esp_ota_abort(s_upload);
    }
    if (err == ESP_OK) {
        esp_app_desc_t description;
        err = esp_ota_get_partition_description(s_upload_partition, &description);
        if (err == ESP_OK && !same_project(&description)) {
            err = ESP_ERR_NOT_SUPPORTED;
        }
        if (err == ESP_OK) {
            err = esp_ota_set_boot_partition(s_upload_partition);
        }
        if (err == ESP_OK) {
            events_add("Uploaded version %s, restarting", description.version);
        }
    }
    if (err != ESP_OK) {
        events_add("The uploaded file was refused");
    }
    set_state(err == ESP_OK ? UPDATE_RESTARTING : UPDATE_IDLE, NULL);
    xSemaphoreGive(s_busy);
    return err;
}

void updater_upload_abort(void)
{
    esp_ota_abort(s_upload);
    set_state(UPDATE_IDLE, NULL);
    xSemaphoreGive(s_busy);
}

static bool selftest(void)
{
    static tbr_state_t thread;
    tbr_get_state(&thread);
    selftest_input_t in = {
        .elapsed_s = uptime_s(),
        .web_ok = s_web_ok && s_web_ok(),
        .wifi_connected = net_wifi_is_connected(),
        .has_network = thread.has_dataset,
        .thread_ok = thread.role >= TBR_ROLE_CHILD,
    };
    switch (selftest_step(&in)) {
    case SELFTEST_WAIT:
        return false;
    case SELFTEST_ACCEPT:
        esp_ota_mark_app_valid_cancel_rollback();
        events_add("The new firmware passed its self-test");
        return true;
    case SELFTEST_ROLLBACK:
        ESP_LOGE(TAG, "Self-test failed, going back to the previous version");
        esp_ota_mark_app_invalid_rollback_and_reboot();
        // Only reached if there is no older version to go back to.
        esp_ota_mark_app_valid_cancel_rollback();
        return true;
    }
    return true;
}

static void updater_task(void *arg)
{
    uint32_t next_check = FIRST_CHECK_S;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        if (s_status.testing) {
            if (selftest()) {
                xSemaphoreTake(s_lock, portMAX_DELAY);
                s_status.testing = false;
                xSemaphoreGive(s_lock);
            }
            continue;
        }
        static settings_t s;
        settings_get(&s);
        if (s.update_check && uptime_s() >= next_check && net_wifi_is_connected()) {
            next_check = uptime_s() + CHECK_EVERY_S;
            if (xSemaphoreTake(s_busy, 0) == pdTRUE) {
                xSemaphoreGive(s_busy);
                if (s.update_auto) {
                    updater_install();
                } else {
                    updater_check();
                }
            }
        }
    }
}

void updater_init(bool (*web_ok)(void))
{
    s_web_ok = web_ok;
    s_lock = xSemaphoreCreateMutex();
    s_busy = xSemaphoreCreateBinary();
    xSemaphoreGive(s_busy);
    snprintf(s_status.current, sizeof(s_status.current), "%s", esp_app_get_description()->version);
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        s_status.testing = true;
        events_add("New firmware, running its self-test");
    }
    xTaskCreate(updater_task, "updater", 4096, NULL, 2, NULL);
}
