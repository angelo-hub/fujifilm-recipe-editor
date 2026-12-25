// Fujifilm recipe remote: pick a film recipe on a small OLED and write it into
// the camera's C1-C3 custom slots over USB. The phone app (fuji-recipe-sync)
// connects over Bluetooth LE to sync the recipe list and write slots too.
// Wiring: see WIRING.md.
#include "buttons.h"
#include "esp_log.h"
#include "fuji.h"
#include "link.h"
#include "nvs_flash.h"
#include "oled.h"
#include "ota.h"
#include "ptp.h"
#include "recipes.h"
#include "ui.h"

#define PIN_OLED_A 18 // SDA (auto-swapped with B if the display isn't found)
#define PIN_OLED_B 17 // SCL
#define PIN_BTN_PREV 4
#define PIN_BTN_NEXT 5
#define PIN_BTN_OK 6

static const char *TAG = "main";

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    if (oled_init(PIN_OLED_A, PIN_OLED_B) == ESP_OK) {
        oled_row_inverted(0, "FUJI RECIPES");
        oled_text(3, 0, "Starting...", false);
        oled_flush();
    }
    buttons_init(PIN_BTN_PREV, PIN_BTN_NEXT, PIN_BTN_OK);
    fuji_init();
    recipes_load();
    ptp_start();
    link_start(); // Bluetooth: the phone app syncs recipes, writes slots and updates firmware
    ota_confirm_boot(); // got this far: keep this firmware rather than roll back
    ESP_LOGI(TAG, "ready: GPIO%d prev, GPIO%d next, GPIO%d ok (hold = back)", PIN_BTN_PREV, PIN_BTN_NEXT, PIN_BTN_OK);
    ui_run();
}
