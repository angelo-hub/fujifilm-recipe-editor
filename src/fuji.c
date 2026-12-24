#include "fuji.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "ptp.h"

static const char *TAG = "fuji";

// One camera conversation at a time (menu task and Bluetooth link task).
static SemaphoreHandle_t s_cam_lock;
static volatile uint32_t s_writes;

void fuji_init(void) { s_cam_lock = xSemaphoreCreateRecursiveMutex(); }

static void cam_lock(void) { xSemaphoreTakeRecursive(s_cam_lock, portMAX_DELAY); }

static void cam_unlock(void) { xSemaphoreGiveRecursive(s_cam_lock); }

uint32_t fuji_write_count(void) { return s_writes; }

#define P_MODE 0xD16E
#define P_SLOT 0xD18C
#define P_NAME 0xD18D
#define P_DR 0xD190
#define P_DR_PRIORITY 0xD191
#define P_FILM 0xD192
#define P_GRAIN 0xD195
#define P_CC 0xD196
#define P_FX_BLUE 0xD197
#define P_SMOOTH_SKIN 0xD198
#define P_WB 0xD199
#define P_WB_R 0xD19A
#define P_WB_B 0xD19B
#define P_KELVIN 0xD19C
#define P_HIGHLIGHT 0xD19D
#define P_SHADOW 0xD19E
#define P_COLOR 0xD19F
#define P_SHARP 0xD1A0
#define P_NR 0xD1A1
#define P_CLARITY 0xD1A2

#define MODE_RAW_CONV_BACKUP 6

static const char *FILMS[] = {
    "?",           "Provia",       "Velvia",      "Astia",        "Pro Neg Hi",    "Pro Neg Std",
    "Monochrome",  "Mono+Ye",      "Mono+R",      "Mono+G",       "Sepia",         "Classic Chrome",
    "Acros",       "Acros+Ye",     "Acros+R",     "Acros+G",      "Eterna",        "Classic Neg",
    "Eterna Bleach", "Nostalgic Neg", "Reala Ace",
};

// High ISO NR wire values for user values -4..+4.
static const uint16_t NR_WIRE[9] = {0x8000, 0x7000, 0x4000, 0x3000, 0x2000, 0x1000, 0x0000, 0x6000, 0x5000};

const char *fuji_film_name(uint16_t f) { return f < sizeof(FILMS) / sizeof(FILMS[0]) ? FILMS[f] : "?"; }

bool fuji_is_mono(uint16_t f) { return (f >= 6 && f <= 10) || (f >= 12 && f <= 15); }

const char *fuji_wb_name(uint16_t wb)
{
    switch (wb) {
    case 0x0002: return "Auto";
    case 0x8020: return "Auto White";
    case 0x8021: return "Auto Ambnc";
    case 0x0004: return "Daylight";
    case 0x0006: return "Incandesc";
    case 0x0008: return "Underwater";
    case 0x8001: return "Fluor 1";
    case 0x8002: return "Fluor 2";
    case 0x8003: return "Fluor 3";
    case 0x8006: return "Shade";
    case 0x8007: return "Kelvin";
    case 0x8008: return "Custom 1";
    case 0x8009: return "Custom 2";
    case 0x800A: return "Custom 3";
    default: return "?";
    }
}

void fuji_fmt10(char *buf, size_t n, int16_t v)
{
    if (v == 0) {
        snprintf(buf, n, "0");
    } else if (v % 10 == 0) {
        snprintf(buf, n, "%+d", v / 10);
    } else {
        int a = v < 0 ? -v : v;
        snprintf(buf, n, "%c%d.%d", v < 0 ? '-' : '+', a / 10, a % 10);
    }
}

// ---------------------------------------------------------------- property helpers

static esp_err_t get_u16(uint16_t code, uint16_t *v)
{
    uint8_t b[4];
    size_t len = 0;
    uint16_t rc = 0;
    esp_err_t err = ptp_get_prop(code, b, sizeof(b), &len, &rc);
    if (err != ESP_OK) return err;
    if (rc != PTP_RC_OK || len < 2) {
        ESP_LOGW(TAG, "get 0x%04X rc 0x%04X len %u", code, rc, (unsigned)len);
        return ESP_FAIL;
    }
    *v = b[0] | (b[1] << 8);
    return ESP_OK;
}

static esp_err_t set_u16(uint16_t code, uint16_t v, uint16_t *rc_out)
{
    uint8_t b[2] = {v & 0xFF, v >> 8};
    uint16_t rc = 0;
    esp_err_t err = ptp_set_prop(code, b, 2, &rc);
    if (rc_out) *rc_out = rc;
    if (err != ESP_OK) return err;
    if (rc != PTP_RC_OK) {
        ESP_LOGW(TAG, "set 0x%04X=0x%04X refused rc 0x%04X", code, v, rc);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static esp_err_t get_name(char *out, size_t cap)
{
    uint8_t b[64];
    size_t len = 0;
    uint16_t rc = 0;
    esp_err_t err = ptp_get_prop(P_NAME, b, sizeof(b), &len, &rc);
    if (err != ESP_OK) return err;
    if (rc != PTP_RC_OK) return ESP_FAIL;
    size_t o = 0;
    if (len >= 1) {
        uint8_t n = b[0];
        for (int i = 0; i < n && 1 + 2 * i + 1 < (int)sizeof(b) && o + 1 < cap; i++) {
            uint16_t c = b[1 + 2 * i] | (b[2 + 2 * i] << 8);
            if (c == 0) break;
            out[o++] = c < 0x80 ? (char)c : '?';
        }
    }
    out[o] = 0;
    return ESP_OK;
}

// Slot names: printable ASCII only, max 14 chars.
static void slot_name_from(const char *src, char *dst)
{
    size_t o = 0;
    for (; *src && o < FUJI_NAME_MAX; src++) dst[o++] = (*src >= 0x20 && *src < 0x7F) ? *src : '_';
    dst[o] = 0;
}

static esp_err_t set_name(const char *name)
{
    char s[FUJI_NAME_MAX + 1];
    slot_name_from(name, s);
    size_t n = strlen(s);
    uint8_t b[1 + 2 * (FUJI_NAME_MAX + 1)];
    b[0] = n + 1; // char count including NUL
    for (size_t i = 0; i <= n; i++) {
        b[1 + 2 * i] = (uint8_t)s[i];
        b[2 + 2 * i] = 0;
    }
    uint16_t rc = 0;
    esp_err_t err = ptp_set_prop(P_NAME, b, 1 + 2 * (n + 1), &rc);
    if (err != ESP_OK) return err;
    return rc == PTP_RC_OK ? ESP_OK : ESP_FAIL;
}

static esp_err_t select_slot(int slot)
{
    esp_err_t err = set_u16(P_SLOT, slot, NULL);
    if (err != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(100));
    uint16_t v = 0;
    if ((err = get_u16(P_SLOT, &v)) != ESP_OK) return err;
    if (v != slot) {
        ESP_LOGE(TAG, "slot select: wanted %d, camera reports %u", slot, v);
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

bool fuji_mode_ok(uint16_t *mode_out)
{
    uint16_t m = 0;
    cam_lock();
    esp_err_t e = get_u16(P_MODE, &m);
    cam_unlock();
    if (e != ESP_OK) return false;
    if (mode_out) *mode_out = m;
    return m == MODE_RAW_CONV_BACKUP;
}

static int16_t nr_from_wire(uint16_t w)
{
    for (int i = 0; i < 9; i++)
        if (NR_WIRE[i] == w) return i - 4;
    return 0;
}

// ---------------------------------------------------------------- read

static esp_err_t read_slot(int slot, fuji_recipe_t *r, char *err, size_t errlen)
{
    memset(r, 0, sizeof(*r));
    if (select_slot(slot) != ESP_OK) {
        snprintf(err, errlen, "Select C%d failed", slot);
        return ESP_FAIL;
    }
    struct { uint16_t code; void *dst; bool is_signed; } map[] = {
        {P_FILM, &r->film_sim, 0}, {P_GRAIN, &r->grain, 0},    {P_CC, &r->color_chrome, 0},
        {P_FX_BLUE, &r->fx_blue, 0}, {P_WB, &r->wb, 0},        {P_KELVIN, &r->kelvin, 0},
        {P_WB_R, &r->wb_r, 1},      {P_WB_B, &r->wb_b, 1},     {P_DR, &r->dr, 0},
        {P_HIGHLIGHT, &r->highlight, 1}, {P_SHADOW, &r->shadow, 1}, {P_COLOR, &r->color, 1},
        {P_SHARP, &r->sharpness, 1}, {P_CLARITY, &r->clarity, 1},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        uint16_t v = 0;
        if (get_u16(map[i].code, &v) != ESP_OK) {
            snprintf(err, errlen, "Read 0x%04X failed", map[i].code);
            return ESP_FAIL;
        }
        *(uint16_t *)map[i].dst = v; // int16 fields share the bit pattern
    }
    uint16_t nr = 0;
    if (get_u16(P_NR, &nr) == ESP_OK) r->nr = nr_from_wire(nr);
    if (r->grain == 6 || r->grain == 7) r->grain = 1; // "Off" reads back with a size
    if (r->dr == 0xFFFF) r->dr = 0;                    // DR Auto / priority active
    get_name(r->name, sizeof(r->name));
    if (r->film_sim == 0xFFFF) snprintf(r->name, sizeof(r->name), "(empty)");
    return ESP_OK;
}

esp_err_t fuji_read_slot(int slot, fuji_recipe_t *r, char *err, size_t errlen)
{
    cam_lock();
    esp_err_t e = read_slot(slot, r, err, errlen);
    cam_unlock();
    return e;
}

// ---------------------------------------------------------------- backup

static void backup_key(int slot, char *k) { snprintf(k, 8, "bak_c%d", slot); }

static void backup_save(int slot, const fuji_recipe_t *r)
{
    nvs_handle_t h;
    if (nvs_open("fuji", NVS_READWRITE, &h) != ESP_OK) return;
    char k[8];
    backup_key(slot, k);
    nvs_set_blob(h, k, r, sizeof(*r));
    nvs_commit(h);
    nvs_close(h);
}

bool fuji_backup_get(int slot, fuji_recipe_t *out)
{
    nvs_handle_t h;
    if (nvs_open("fuji", NVS_READONLY, &h) != ESP_OK) return false;
    char k[8];
    backup_key(slot, k);
    size_t n = sizeof(*out);
    bool ok = nvs_get_blob(h, k, out, &n) == ESP_OK && n == sizeof(*out);
    nvs_close(h);
    return ok;
}

// ---------------------------------------------------------------- write

typedef struct {
    uint16_t code;
    uint16_t value;
    const char *label;
} step_t;

static esp_err_t write_slot(int slot, const fuji_recipe_t *r, fuji_progress_cb cb, char *err, size_t errlen);

esp_err_t fuji_write_slot(int slot, const fuji_recipe_t *r, fuji_progress_cb cb, char *err, size_t errlen)
{
    // Copy first: an undo passes the backup, which this write replaces.
    fuji_recipe_t copy = *r;
    cam_lock();
    esp_err_t e = write_slot(slot, &copy, cb, err, errlen);
    s_writes++;
    cam_unlock();
    return e;
}

static esp_err_t write_slot(int slot, const fuji_recipe_t *r, fuji_progress_cb cb, char *err, size_t errlen)
{
    uint16_t mode = 0;
    if (!fuji_mode_ok(&mode)) {
        snprintf(err, errlen, "Set USB RAW CONV mode (%u)", mode);
        return ESP_ERR_INVALID_STATE;
    }

    // 1. Backup the current contents of the slot.
    if (cb) cb("Backing up");
    fuji_recipe_t old;
    if (read_slot(slot, &old, err, errlen) != ESP_OK) return ESP_FAIL;
    backup_save(slot, &old);

    // 2. Select the slot (fuji_read_slot already did, but re-check).
    if (select_slot(slot) != ESP_OK) {
        snprintf(err, errlen, "Select C%d failed", slot);
        return ESP_FAIL;
    }

    // 3. Name.
    if (cb) cb("Name");
    if (set_name(r->name) != ESP_OK) {
        snprintf(err, errlen, "Name refused");
        return ESP_FAIL;
    }

    // 4. Properties, in the documented order, 20 ms apart.
    bool mono = fuji_is_mono(r->film_sim);
    int nr_i = r->nr < -4 ? 0 : r->nr > 4 ? 8 : r->nr + 4;
    step_t steps[20];
    int n = 0;
    steps[n++] = (step_t){P_FILM, r->film_sim, "Film sim"};
    steps[n++] = (step_t){P_DR_PRIORITY, 0, "D-Range Pri"};
    if (r->dr) steps[n++] = (step_t){P_DR, r->dr, "Dyn range"};
    steps[n++] = (step_t){P_GRAIN, r->grain, "Grain"};
    if (!mono) steps[n++] = (step_t){P_CC, r->color_chrome, "Color Chrome"};
    if (!mono) steps[n++] = (step_t){P_FX_BLUE, r->fx_blue, "CC FX Blue"};
    steps[n++] = (step_t){P_SMOOTH_SKIN, 1, "Smooth skin"};
    steps[n++] = (step_t){P_WB, r->wb, "White bal"};
    if (r->wb == FUJI_WB_KELVIN) steps[n++] = (step_t){P_KELVIN, r->kelvin, "Kelvin"};
    if (!mono) steps[n++] = (step_t){P_WB_R, (uint16_t)r->wb_r, "WB shift R"};
    if (!mono) steps[n++] = (step_t){P_WB_B, (uint16_t)r->wb_b, "WB shift B"};
    steps[n++] = (step_t){P_HIGHLIGHT, (uint16_t)r->highlight, "Highlight"};
    steps[n++] = (step_t){P_SHADOW, (uint16_t)r->shadow, "Shadow"};
    if (!mono) steps[n++] = (step_t){P_COLOR, (uint16_t)r->color, "Color"};
    steps[n++] = (step_t){P_SHARP, (uint16_t)r->sharpness, "Sharpness"};
    steps[n++] = (step_t){P_NR, NR_WIRE[nr_i], "Noise red"};
    steps[n++] = (step_t){P_CLARITY, (uint16_t)r->clarity, "Clarity"};

    for (int i = 0; i < n; i++) {
        if (cb) cb(steps[i].label);
        uint16_t rc = 0;
        if (set_u16(steps[i].code, steps[i].value, &rc) != ESP_OK) {
            snprintf(err, errlen, "%s refused %04X", steps[i].label, rc);
            return ESP_FAIL; // partial write; undo backup is saved
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    // 5. Verify: read everything back (a write can return OK without landing).
    if (cb) cb("Verifying");
    for (int i = 0; i < n; i++) {
        uint16_t v = 0;
        if (get_u16(steps[i].code, &v) != ESP_OK) {
            snprintf(err, errlen, "Readback %s fail", steps[i].label);
            return ESP_FAIL;
        }
        bool ok = v == steps[i].value;
        if (steps[i].code == P_GRAIN && steps[i].value == 1) ok = v == 1 || v == 6 || v == 7;
        if (!ok) {
            snprintf(err, errlen, "%s: %u!=%u", steps[i].label, v, steps[i].value);
            return ESP_FAIL;
        }
    }
    char want[FUJI_NAME_MAX + 1], got[32];
    slot_name_from(r->name, want);
    if (get_name(got, sizeof(got)) != ESP_OK || strcmp(want, got) != 0) {
        snprintf(err, errlen, "Name readback differs");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "C%d <- %s verified", slot, r->name);
    return ESP_OK;
}
