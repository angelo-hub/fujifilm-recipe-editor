// Over-the-air firmware update from the phone app (ota.* ops in link.c). The
// image is written to the inactive app slot as it arrives, checked against the
// SHA-256 the app sent, and booted once on trial (see ota_confirm_boot).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// Starts an update of `size` bytes whose SHA-256 is `sha256_hex` (64 hex digits).
esp_err_t ota_begin(size_t size, const char *sha256_hex, char *err, size_t errlen);

// Writes the next piece; `offset` must equal the bytes received so far.
esp_err_t ota_write(size_t offset, const uint8_t *data, size_t len, char *err, size_t errlen);

// Checks the whole image and makes it the next boot. Call esp_restart() after.
esp_err_t ota_finish(char *err, size_t errlen);

// Drops an update in progress (the phone disconnected, or asked to cancel).
void ota_abort(void);

bool ota_active(void);
size_t ota_received(void);
size_t ota_size(void);

// Called once the firmware has started properly: keeps this image instead of
// rolling back to the previous one on the next reset.
void ota_confirm_boot(void);
