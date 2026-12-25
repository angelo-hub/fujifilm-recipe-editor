// Three buttons to GND with internal pull-ups.
// Prev/Next auto-repeat while held. OK: short press = OK, hold = BACK.
#pragma once
#include <stdbool.h>
#include "freertos/FreeRTOS.h"

typedef enum { BTN_PREV, BTN_NEXT, BTN_OK, BTN_BACK } btn_event_t;

void buttons_init(int gpio_prev, int gpio_next, int gpio_ok);
// Returns true and fills *ev if an event arrived within `wait` ticks.
bool buttons_get(btn_event_t *ev, TickType_t wait);
