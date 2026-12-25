// Bluetooth LE link to the phone app (Fuji Link service, see link.c).
#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

esp_err_t ble_start(void);

// True while a phone is connected and listening for notifications.
bool ble_connected(void);

// Next complete line the phone sent (malloc'd, caller frees), or NULL after `wait`.
char *ble_next_line(TickType_t wait);

// Sends one line (newline added), split into MTU-sized notifications.
esp_err_t ble_send_line(const char *line);
