// SSD1306 128x64 I2C OLED with a local framebuffer and a 6x8 text grid
// (21 columns x 8 rows).
#pragma once
#include <stdbool.h>
#include "esp_err.h"

#define OLED_W 128
#define OLED_H 64
#define OLED_COLS 21
#define OLED_ROWS 8

// Probes both pin orders and both addresses (0x3C/0x3D).
esp_err_t oled_init(int pin_a, int pin_b);
void oled_clear(void);
// Draws text at a text row/column. Inverted draws white background, black text.
void oled_text(int row, int col, const char *s, bool inverted);
// Fills a whole text row with inverted background, then draws the text.
void oled_row_inverted(int row, const char *s);
void oled_flush(void);
bool oled_ready(void);
// If the display was not found, tries again (at most every 2 s).
void oled_retry(void);
