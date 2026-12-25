// Fujifilm X-series custom slot (C1..C7) access over PTP.
// Property codes and write order follow fujikit's FUJIFILM-PROTOCOL.md (section 2).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define FUJI_NAME_MAX 14 // printable ASCII chars the camera accepts for a slot name

typedef struct {
    char name[32];          // recipe name (slot name is the first 14 chars)
    uint16_t film_sim;      // 1..20, see fuji_film_name()
    uint16_t grain;         // 1 off, 2 weak-small, 3 strong-small, 4 weak-large, 5 strong-large
    uint16_t color_chrome;  // 1 off, 2 weak, 3 strong
    uint16_t fx_blue;       // 1 off, 2 weak, 3 strong
    uint16_t wb;            // D199 code (0x0002 auto, 0x8007 kelvin, ...)
    uint16_t kelvin;        // only used when wb == FUJI_WB_KELVIN
    int16_t wb_r, wb_b;     // -9..+9
    uint16_t dr;            // 100/200/400, 0 = leave as is
    int16_t highlight;      // x10, -20..+40 step 5
    int16_t shadow;         // x10, -20..+40 step 5
    int16_t color;          // x10, -40..+40
    int16_t sharpness;      // x10, -40..+40
    int16_t nr;             // -4..+4 (user scale)
    int16_t clarity;        // x10, -50..+50
} fuji_recipe_t;

#define FUJI_WB_AUTO 0x0002
#define FUJI_WB_KELVIN 0x8007

typedef void (*fuji_progress_cb)(const char *step);

// Call once at startup, before any task uses the functions below.
void fuji_init(void);

// Checks the camera is in USB RAW CONV./BACKUP RESTORE mode (D16E == 6).
bool fuji_mode_ok(uint16_t *mode_out);

// The camera calls below are serialized: the menu and the Bluetooth link both
// use them, and a slot read or write is a sequence (select the slot, then read
// or write its properties) that must not interleave with another.

// Reads slot 1..7 into *out (name = slot name on the camera).
esp_err_t fuji_read_slot(int slot, fuji_recipe_t *out, char *err, size_t errlen);

// Writes a recipe into slot 1..7 and verifies by reading it back. Saves the
// slot's previous contents as the undo backup first.
esp_err_t fuji_write_slot(int slot, const fuji_recipe_t *r, fuji_progress_cb cb, char *err, size_t errlen);

// Undo backup for a slot, saved in NVS by the last fuji_write_slot().
bool fuji_backup_get(int slot, fuji_recipe_t *out);

// Counts slot writes (buttons or Bluetooth), so every screen can tell a slot
// changed under it and re-read it.
uint32_t fuji_write_count(void);

bool fuji_is_mono(uint16_t film_sim);
const char *fuji_film_name(uint16_t film_sim);
const char *fuji_wb_name(uint16_t wb);
// Formats an x10 value: 15 -> "+1.5", -20 -> "-2", 0 -> "0".
void fuji_fmt10(char *buf, size_t n, int16_t v);
