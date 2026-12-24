#include "ota.h"

#include <stdio.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "mbedtls/sha256.h"

static const char *TAG = "ota";

static esp_ota_handle_t s_handle;
static const esp_partition_t *s_part;
static mbedtls_sha256_context s_sha;
static uint8_t s_want[32];
static size_t s_size, s_received;
static volatile bool s_active;

bool ota_active(void) { return s_active; }
size_t ota_received(void) { return s_received; }
size_t ota_size(void) { return s_size; }

static bool parse_hex(const char *hex, uint8_t *out, size_t n)
{
    if (!hex || strlen(hex) != n * 2) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(hex + 2 * i, "%2x", &v) != 1) return false;
        out[i] = (uint8_t)v;
    }
    return true;
}

void ota_abort(void)
{
    if (!s_active) return;
    esp_ota_abort(s_handle);
    mbedtls_sha256_free(&s_sha);
    s_active = false;
    ESP_LOGW(TAG, "update cancelled at %u of %u bytes", (unsigned)s_received, (unsigned)s_size);
}

esp_err_t ota_begin(size_t size, const char *sha256_hex, char *err, size_t errlen)
{
    ota_abort();
    s_part = esp_ota_get_next_update_partition(NULL);
    if (!s_part) {
        snprintf(err, errlen, "no update partition; flash 0.3.0+ over USB once");
        return ESP_ERR_NOT_FOUND;
    }
    if (size < 1024 || size > s_part->size) {
        snprintf(err, errlen, "image size %u does not fit", (unsigned)size);
        return ESP_ERR_INVALID_SIZE;
    }
    if (!parse_hex(sha256_hex, s_want, sizeof(s_want))) {
        snprintf(err, errlen, "sha256 must be 64 hex digits");
        return ESP_ERR_INVALID_ARG;
    }
    // Sequential writes erase sector by sector, so Bluetooth keeps running.
    esp_err_t e = esp_ota_begin(s_part, OTA_WITH_SEQUENTIAL_WRITES, &s_handle);
    if (e != ESP_OK) {
        snprintf(err, errlen, "ota begin: %s", esp_err_to_name(e));
        return e;
    }
    mbedtls_sha256_init(&s_sha);
    mbedtls_sha256_starts(&s_sha, 0);
    s_size = size;
    s_received = 0;
    s_active = true;
    ESP_LOGI(TAG, "updating %s with %u bytes", s_part->label, (unsigned)size);
    return ESP_OK;
}

// The first piece holds the image's app description: refuse other projects.
static bool image_is_ours(const uint8_t *data, size_t len, char *err, size_t errlen)
{
    size_t at = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    if (len < at + sizeof(esp_app_desc_t)) return true; // too short to tell; esp_ota_end checks the rest
    const esp_image_header_t *hdr = (const esp_image_header_t *)data;
    const esp_app_desc_t *desc = (const esp_app_desc_t *)(data + at);
    if (hdr->magic != ESP_IMAGE_HEADER_MAGIC || desc->magic_word != ESP_APP_DESC_MAGIC_WORD) {
        snprintf(err, errlen, "not an ESP32 app image");
        return false;
    }
    if (strncmp(desc->project_name, esp_app_get_description()->project_name, sizeof(desc->project_name))) {
        snprintf(err, errlen, "image is for \"%.20s\", not this remote", desc->project_name);
        return false;
    }
    ESP_LOGI(TAG, "incoming version %.32s", desc->version);
    return true;
}

esp_err_t ota_write(size_t offset, const uint8_t *data, size_t len, char *err, size_t errlen)
{
    if (!s_active) {
        snprintf(err, errlen, "no update in progress");
        return ESP_ERR_INVALID_STATE;
    }
    if (offset != s_received) {
        snprintf(err, errlen, "expected offset %u", (unsigned)s_received);
        return ESP_ERR_INVALID_ARG;
    }
    if (s_received + len > s_size) {
        snprintf(err, errlen, "more data than announced");
        ota_abort();
        return ESP_ERR_INVALID_SIZE;
    }
    if (offset == 0 && !image_is_ours(data, len, err, errlen)) {
        ota_abort();
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t e = esp_ota_write(s_handle, data, len);
    if (e != ESP_OK) {
        snprintf(err, errlen, "flash write: %s", esp_err_to_name(e));
        ota_abort();
        return e;
    }
    mbedtls_sha256_update(&s_sha, data, len);
    s_received += len;
    return ESP_OK;
}

esp_err_t ota_finish(char *err, size_t errlen)
{
    if (!s_active) {
        snprintf(err, errlen, "no update in progress");
        return ESP_ERR_INVALID_STATE;
    }
    if (s_received != s_size) {
        snprintf(err, errlen, "got %u of %u bytes", (unsigned)s_received, (unsigned)s_size);
        ota_abort();
        return ESP_ERR_INVALID_SIZE;
    }
    uint8_t got[32];
    mbedtls_sha256_finish(&s_sha, got);
    if (memcmp(got, s_want, sizeof(got))) {
        snprintf(err, errlen, "sha256 does not match; image corrupted");
        ota_abort();
        return ESP_ERR_INVALID_CRC;
    }
    mbedtls_sha256_free(&s_sha);
    s_active = false;
    esp_err_t e = esp_ota_end(s_handle); // validates the image
    if (e == ESP_OK) e = esp_ota_set_boot_partition(s_part);
    if (e != ESP_OK) {
        snprintf(err, errlen, "image rejected: %s", esp_err_to_name(e));
        return e;
    }
    ESP_LOGI(TAG, "update written to %s; restarting", s_part->label);
    return ESP_OK;
}

void ota_confirm_boot(void)
{
    esp_ota_img_states_t state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "new firmware %s confirmed", esp_app_get_description()->version);
    }
}
