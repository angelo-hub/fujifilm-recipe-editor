// Three-button menu: PREV / NEXT move, OK selects, hold OK goes back.
//
// Home (C1..C3 with current names) -> Slot menu (recipes, current, undo)
//   -> Detail (scrollable settings) -> Confirm -> Writing -> Result
#include "ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "ble.h"
#include "buttons.h"
#include "esp_log.h"
#include "fuji.h"
#include "oled.h"
#include "ota.h"
#include "ptp.h"
#include "recipes.h"

static const char *TAG = "ui";

#define NUM_SLOTS 3
#define LIST_ROWS (OLED_ROWS - 1) // row 0 is the title bar

typedef enum { S_HOME, S_SLOT, S_DETAIL, S_CONFIRM, S_RESULT } screen_t;
typedef enum { SRC_RECIPE, SRC_CURRENT, SRC_BACKUP } source_t;

static screen_t s_screen = S_HOME;
static int s_slot = 1;            // 1..3
static int s_cursor, s_top;       // list cursor + scroll
static int s_detail_top;
static source_t s_src;
static fuji_recipe_t s_sel;       // recipe being viewed / written
static char s_result[3][OLED_COLS + 1];

static fuji_recipe_t s_cam[NUM_SLOTS];
static bool s_cam_ok[NUM_SLOTS];
static uint32_t s_seen_gen;
static uint32_t s_seen_writes; // fuji_write_count() when C1-C3 were last read
static uint32_t s_seen_rev;    // recipes_rev() the slot menu was built from
static char s_status[OLED_COLS + 1];

// ---------------------------------------------------------------- helpers

static void title(const char *s) { oled_row_inverted(0, s); }

static void line(int row, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void line(int row, const char *fmt, ...)
{
    char buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    oled_text(row, 0, buf, false);
}

static void message(const char *t, const char *a, const char *b)
{
    oled_clear();
    title(t);
    if (a) line(3, "%s", a);
    if (b) line(4, "%s", b);
    oled_flush();
}

static void update_status(void)
{
    switch (ptp_state()) {
    case CAM_NONE: snprintf(s_status, sizeof(s_status), "No camera"); break;
    case CAM_OPENING: snprintf(s_status, sizeof(s_status), "Connecting..."); break;
    case CAM_READY: snprintf(s_status, sizeof(s_status), "%s ready", ptp_model()); break;
    case CAM_ERROR: snprintf(s_status, sizeof(s_status), "Err %s", ptp_error()); break;
    }
}

static void refresh_slots(void)
{
    memset(s_cam_ok, 0, sizeof(s_cam_ok));
    if (ptp_state() != CAM_READY) return;
    uint16_t mode = 0;
    if (!fuji_mode_ok(&mode)) {
        snprintf(s_status, sizeof(s_status), "Set USB RAW CONV");
        ESP_LOGW(TAG, "camera USB mode is %u, need 6 (USB RAW CONV./BACKUP RESTORE)", mode);
        return;
    }
    message("Reading camera", "Reading C1-C3...", NULL);
    s_seen_writes = fuji_write_count();
    for (int i = 0; i < NUM_SLOTS; i++) {
        char err[40];
        s_cam_ok[i] = fuji_read_slot(i + 1, &s_cam[i], err, sizeof(err)) == ESP_OK;
        if (!s_cam_ok[i]) ESP_LOGW(TAG, "C%d: %s", i + 1, err);
        else ESP_LOGI(TAG, "C%d: %s (%s)", i + 1, s_cam[i].name, fuji_film_name(s_cam[i].film_sim));
    }
}

static int detail_lines(const fuji_recipe_t *r, char out[][OLED_COLS + 1])
{
    static const char *LVL[] = {"?", "Off", "Weak", "Strong"};
    static const char *GRAIN[] = {"?", "Off", "Weak Sm", "Strong Sm", "Weak Lg", "Strong Lg", "Off", "Off"};
    char a[8], b[8];
    int n = 0;
    snprintf(out[n++], OLED_COLS + 1, "%s", fuji_film_name(r->film_sim));
    snprintf(out[n++], OLED_COLS + 1, "Grain %s", r->grain <= 7 ? GRAIN[r->grain] : "?");
    if (!fuji_is_mono(r->film_sim)) {
        snprintf(out[n++], OLED_COLS + 1, "CC %s FXB %s", r->color_chrome <= 3 ? LVL[r->color_chrome] : "?",
                 r->fx_blue <= 3 ? LVL[r->fx_blue] : "?");
    }
    if (r->wb == FUJI_WB_KELVIN) snprintf(out[n++], OLED_COLS + 1, "WB %uK", r->kelvin);
    else snprintf(out[n++], OLED_COLS + 1, "WB %s", fuji_wb_name(r->wb));
    if (!fuji_is_mono(r->film_sim)) snprintf(out[n++], OLED_COLS + 1, "Shift R%+d B%+d", r->wb_r, r->wb_b);
    if (r->dr) snprintf(out[n++], OLED_COLS + 1, "DR%u", r->dr);
    else snprintf(out[n++], OLED_COLS + 1, "DR auto/unchanged");
    fuji_fmt10(a, sizeof(a), r->highlight);
    fuji_fmt10(b, sizeof(b), r->shadow);
    snprintf(out[n++], OLED_COLS + 1, "High %s Shad %s", a, b);
    fuji_fmt10(a, sizeof(a), r->color);
    fuji_fmt10(b, sizeof(b), r->sharpness);
    if (!fuji_is_mono(r->film_sim)) snprintf(out[n++], OLED_COLS + 1, "Color %s Sharp %s", a, b);
    else snprintf(out[n++], OLED_COLS + 1, "Sharp %s", b);
    fuji_fmt10(a, sizeof(a), r->clarity);
    snprintf(out[n++], OLED_COLS + 1, "NR %+d Clarity %s", r->nr, a);
    return n;
}

// Slot menu items: recipes..., "Current settings", "Undo last write" (if any).
static int slot_items(void)
{
    fuji_recipe_t tmp;
    return recipes_count() + 1 + (fuji_backup_get(s_slot, &tmp) ? 1 : 0);
}

static void slot_item_label(int i, char *buf, size_t n)
{
    int rc = recipes_count();
    if (i < rc) snprintf(buf, n, "%s", recipes_get(i)->name);
    else if (i == rc) snprintf(buf, n, "[Current settings]");
    else snprintf(buf, n, "[Undo last write]");
}

static void keep_visible(int count)
{
    if (s_cursor < 0) s_cursor = count - 1;
    if (s_cursor >= count) s_cursor = 0;
    if (s_cursor < s_top) s_top = s_cursor;
    if (s_cursor >= s_top + LIST_ROWS) s_top = s_cursor - LIST_ROWS + 1;
}

// ---------------------------------------------------------------- drawing

static void draw(void)
{
    char buf[OLED_COLS + 8];
    oled_clear();
    switch (s_screen) {
    case S_HOME:
        title("FUJI RECIPES");
        line(1, "%s", s_status);
        for (int i = 0; i < NUM_SLOTS; i++) {
            const char *name = s_cam_ok[i] ? s_cam[i].name : "--";
            snprintf(buf, sizeof(buf), "%cC%d %s", s_cursor == i ? '>' : ' ', i + 1, name);
            oled_text(3 + i, 0, buf, s_cursor == i);
        }
        line(7, ble_connected() ? "Phone connected" : "OK:open  hold:back");
        break;

    case S_SLOT: {
        snprintf(buf, sizeof(buf), "C%d: %s", s_slot, s_cam_ok[s_slot - 1] ? s_cam[s_slot - 1].name : "--");
        title(buf);
        int count = slot_items();
        for (int r = 0; r < LIST_ROWS && s_top + r < count; r++) {
            int i = s_top + r;
            char label[OLED_COLS];
            slot_item_label(i, label, sizeof(label));
            snprintf(buf, sizeof(buf), "%c%s", i == s_cursor ? '>' : ' ', label);
            oled_text(1 + r, 0, buf, i == s_cursor);
        }
        break;
    }

    case S_DETAIL: {
        title(s_sel.name);
        char lines[12][OLED_COLS + 1];
        int n = detail_lines(&s_sel, lines);
        for (int r = 0; r < LIST_ROWS - 1 && s_detail_top + r < n; r++) line(1 + r, "%s", lines[s_detail_top + r]);
        line(7, s_src == SRC_CURRENT ? "hold OK: back" : "OK: write to C%d", s_slot);
        break;
    }

    case S_CONFIRM:
        snprintf(buf, sizeof(buf), "Write to C%d?", s_slot);
        title(buf);
        line(2, "%s", s_sel.name);
        line(3, "%s", fuji_film_name(s_sel.film_sim));
        line(5, "OK      = write");
        line(6, "hold OK = cancel");
        break;

    case S_RESULT:
        title(s_result[0]);
        line(2, "%s", s_result[1]);
        line(3, "%s", s_result[2]);
        line(7, "any button: home");
        break;
    }
    oled_flush();
}

// ---------------------------------------------------------------- actions

static void progress(const char *step)
{
    char buf[OLED_COLS + 8];
    oled_clear();
    snprintf(buf, sizeof(buf), "Writing C%d", s_slot);
    title(buf);
    line(2, "%s", s_sel.name);
    line(4, "%s...", step);
    oled_flush();
}

static void do_write(void)
{
    if (ptp_state() != CAM_READY) {
        snprintf(s_result[0], sizeof(s_result[0]), "Not written");
        snprintf(s_result[1], sizeof(s_result[1]), "No camera connected");
        s_result[2][0] = 0;
        s_screen = S_RESULT;
        return;
    }
    char err[48] = "";
    esp_err_t e = fuji_write_slot(s_slot, &s_sel, progress, err, sizeof(err));
    if (e == ESP_OK) {
        snprintf(s_result[0], sizeof(s_result[0]), "C%d written", s_slot);
        snprintf(s_result[1], sizeof(s_result[1]), "%s", s_sel.name);
        snprintf(s_result[2], sizeof(s_result[2]), "Verified OK");
    } else {
        snprintf(s_result[0], sizeof(s_result[0]), "Write failed");
        snprintf(s_result[1], sizeof(s_result[1]), "%.21s", err);
        snprintf(s_result[2], sizeof(s_result[2]), "Undo is in C%d menu", s_slot);
        ESP_LOGE(TAG, "write C%d failed: %s", s_slot, err);
    }
    // Re-read the slot so the home screen shows what the camera has now.
    char rerr[40];
    s_cam_ok[s_slot - 1] = fuji_read_slot(s_slot, &s_cam[s_slot - 1], rerr, sizeof(rerr)) == ESP_OK;
    s_seen_writes = fuji_write_count();
    s_screen = S_RESULT;
}

static void on_button(btn_event_t ev)
{
    switch (s_screen) {
    case S_HOME:
        if (ev == BTN_PREV) s_cursor = (s_cursor + NUM_SLOTS - 1) % NUM_SLOTS;
        if (ev == BTN_NEXT) s_cursor = (s_cursor + 1) % NUM_SLOTS;
        if (ev == BTN_OK) {
            s_slot = s_cursor + 1;
            s_screen = S_SLOT;
            s_cursor = s_top = 0;
        }
        break;

    case S_SLOT: {
        int count = slot_items();
        if (ev == BTN_PREV) s_cursor--;
        if (ev == BTN_NEXT) s_cursor++;
        keep_visible(count);
        if (ev == BTN_BACK) {
            s_screen = S_HOME;
            s_cursor = s_slot - 1;
            s_top = 0;
        }
        if (ev == BTN_OK) {
            int rc = recipes_count();
            if (s_cursor < rc) {
                s_src = SRC_RECIPE;
                s_sel = *recipes_get(s_cursor);
            } else if (s_cursor == rc) {
                if (!s_cam_ok[s_slot - 1]) break;
                s_src = SRC_CURRENT;
                s_sel = s_cam[s_slot - 1];
            } else {
                s_src = SRC_BACKUP;
                fuji_backup_get(s_slot, &s_sel);
            }
            s_detail_top = 0;
            s_screen = S_DETAIL;
        }
        break;
    }

    case S_DETAIL: {
        char lines[12][OLED_COLS + 1];
        int n = detail_lines(&s_sel, lines);
        int max_top = n > LIST_ROWS - 1 ? n - (LIST_ROWS - 1) : 0;
        if (ev == BTN_PREV && s_detail_top > 0) s_detail_top--;
        if (ev == BTN_NEXT && s_detail_top < max_top) s_detail_top++;
        if (ev == BTN_BACK) s_screen = S_SLOT;
        if (ev == BTN_OK && s_src != SRC_CURRENT) s_screen = S_CONFIRM;
        break;
    }

    case S_CONFIRM:
        if (ev == BTN_BACK) s_screen = S_DETAIL;
        if (ev == BTN_OK) do_write();
        break;

    case S_RESULT:
        s_screen = S_HOME;
        s_cursor = s_slot - 1;
        s_top = 0;
        break;
    }
}

// Shown instead of the menus while the phone sends new firmware.
static void draw_update(void)
{
    size_t size = ota_size();
    int pct = size ? (int)(ota_received() * 100 / size) : 0;
    oled_clear();
    title("UPDATING");
    line(2, "Firmware %d%%", pct);
    char bar[OLED_COLS + 1];
    int filled = pct * OLED_COLS / 100;
    for (int i = 0; i < OLED_COLS; i++) bar[i] = i < filled ? '#' : '.';
    bar[OLED_COLS] = 0;
    line(4, "%s", bar);
    line(6, "Keep the phone near");
    oled_flush();
}

void ui_run(void)
{
    cam_state_t last_state = (cam_state_t)-1;
    s_seen_rev = recipes_rev();
    for (;;) {
        cam_state_t st = ptp_state();
        if (st != last_state) {
            last_state = st;
            update_status();
            if (st != CAM_READY) memset(s_cam_ok, 0, sizeof(s_cam_ok));
        }
        if (st == CAM_READY && ptp_generation() != s_seen_gen) {
            s_seen_gen = ptp_generation();
            update_status();
            refresh_slots();
        }
        // The phone wrote a slot: re-read the names shown on the home screen.
        if (st == CAM_READY && fuji_write_count() != s_seen_writes && s_screen == S_HOME) refresh_slots();
        // The phone replaced the recipe list: leave any menu built from the old one.
        if (recipes_rev() != s_seen_rev) {
            s_seen_rev = recipes_rev();
            if (s_screen != S_HOME && s_screen != S_RESULT) {
                s_screen = S_HOME;
                s_cursor = s_slot - 1;
                s_top = 0;
            }
        }
        oled_retry();
        if (ota_active()) {
            draw_update();
            vTaskDelay(pdMS_TO_TICKS(250));
            continue; // buttons wait until the update ends
        }
        draw();
        btn_event_t ev;
        if (buttons_get(&ev, pdMS_TO_TICKS(250))) on_button(ev);
    }
}
