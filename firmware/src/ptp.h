// Minimal PTP (ISO 15740) client over the ESP32-S3 USB host port.
// One camera at a time. All calls are blocking and serialized; call them from
// any task except the USB tasks themselves.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define PTP_RC_OK 0x2001
#define PTP_RC_SESSION_ALREADY_OPEN 0x201E

typedef enum {
    CAM_NONE,       // nothing plugged in
    CAM_OPENING,    // device attached, session being opened
    CAM_READY,      // session open
    CAM_ERROR,      // attached but unusable (see ptp_error())
} cam_state_t;

void ptp_start(void);
cam_state_t ptp_state(void);
const char *ptp_model(void);
const char *ptp_error(void);
// Increments every time a camera is (re)connected, so the UI can refresh.
uint32_t ptp_generation(void);

// GetDevicePropValue. Copies up to `cap` bytes of the value; *len is set to the
// full value length. *rc is the PTP response code.
esp_err_t ptp_get_prop(uint16_t code, uint8_t *buf, size_t cap, size_t *len, uint16_t *rc);
// SetDevicePropValue.
esp_err_t ptp_set_prop(uint16_t code, const uint8_t *data, size_t len, uint16_t *rc);
