#include "oled.h"

#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "font5x7.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "oled";

#define USE_HW_I2C 0

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;
static uint8_t s_fb[OLED_W * OLED_H / 8];
static uint8_t s_sent[sizeof(s_fb)];
static bool s_sent_valid;

// Software I2C fallback, used when the hardware controller can't talk to the
// display (e.g. a module without its own pull-up resistors).
static bool s_sw;
static int s_sw_sda, s_sw_scl;
static uint8_t s_addr;

static esp_err_t sw_transmit(const uint8_t *buf, size_t n);

static esp_err_t transmit(const uint8_t *buf, size_t n)
{
    if (s_sw) return sw_transmit(buf, n);
    if (s_dev) return i2c_master_transmit(s_dev, buf, n, 500);
    return ESP_ERR_INVALID_STATE;
}

static esp_err_t cmds(const uint8_t *c, size_t n)
{
    uint8_t buf[32];
    if (n + 1 > sizeof(buf)) return ESP_ERR_INVALID_SIZE;
    buf[0] = 0x00; // control byte: command stream
    memcpy(buf + 1, c, n);
    return transmit(buf, n + 1);
}

static bool try_bus(int sda, int scl, uint8_t *addr_out)
{
    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = sda,
        .scl_io_num = scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    if (i2c_new_master_bus(&cfg, &s_bus) != ESP_OK) return false;
    const uint8_t addrs[] = {0x3C, 0x3D};
    for (int i = 0; i < 2; i++) {
        if (i2c_master_probe(s_bus, addrs[i], 50) == ESP_OK) {
            *addr_out = addrs[i];
            return true;
        }
    }
    i2c_del_master_bus(s_bus);
    s_bus = NULL;
    return false;
}

// ---------------------------------------------------------------- diagnostics

// The display module has its own pull-up resistors on SDA/SCL, so when it is
// powered and wired, both lines read high even with our pull-downs enabled.
static int level_with_pulldown(int pin)
{
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(pin, GPIO_PULLDOWN_ONLY);
    esp_rom_delay_us(200);
    return gpio_get_level(pin);
}

// Software I2C: release = input with pull-up (line goes high), drive = output low.
static void bb_set(int pin, int high)
{
    if (high) {
        gpio_set_direction(pin, GPIO_MODE_INPUT);
        gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
    } else {
        gpio_set_direction(pin, GPIO_MODE_OUTPUT);
        gpio_set_level(pin, 0);
    }
    esp_rom_delay_us(10);
}

// Clocks out a display that was left mid-transfer holding SDA low.
static void bb_recover(int sda, int scl)
{
    bb_set(sda, 1);
    for (int i = 0; i < 9; i++) {
        bb_set(scl, 0);
        bb_set(scl, 1);
    }
    bb_set(sda, 0); // stop
    bb_set(sda, 1);
}

static bool bb_probe(int sda, int scl, uint8_t addr)
{
    bb_set(sda, 1);
    bb_set(scl, 1);
    bb_set(sda, 0); // start
    bb_set(scl, 0);
    uint8_t byte = addr << 1;
    for (int i = 7; i >= 0; i--) {
        bb_set(sda, (byte >> i) & 1);
        bb_set(scl, 1);
        bb_set(scl, 0);
    }
    bb_set(sda, 1); // release for ACK
    bb_set(scl, 1);
    bool ack = gpio_get_level(sda) == 0;
    bb_set(scl, 0);
    bb_set(sda, 0); // stop
    bb_set(scl, 1);
    bb_set(sda, 1);
    return ack;
}

#define SW_DELAY_US 20

static inline void sw_line(int pin, int high)
{
    gpio_set_level(pin, high); // open-drain: 1 releases the line to the pull-up
    esp_rom_delay_us(SW_DELAY_US);
}

static bool sw_byte(uint8_t b)
{
    for (int i = 7; i >= 0; i--) {
        sw_line(s_sw_sda, (b >> i) & 1);
        sw_line(s_sw_scl, 1);
        sw_line(s_sw_scl, 0);
    }
    sw_line(s_sw_sda, 1);
    sw_line(s_sw_scl, 1);
    bool ack = gpio_get_level(s_sw_sda) == 0;
    sw_line(s_sw_scl, 0);
    return ack;
}

static esp_err_t sw_transmit(const uint8_t *buf, size_t n)
{
    sw_line(s_sw_sda, 1);
    sw_line(s_sw_scl, 1);
    sw_line(s_sw_sda, 0); // start
    sw_line(s_sw_scl, 0);
    bool ok = sw_byte(s_addr << 1);
    for (size_t i = 0; ok && i < n; i++) ok = sw_byte(buf[i]);
    sw_line(s_sw_sda, 0); // stop
    sw_line(s_sw_scl, 1);
    sw_line(s_sw_sda, 1);
    return ok ? ESP_OK : ESP_FAIL;
}

static void sw_setup(int sda, int scl)
{
    const int pins[2] = {sda, scl};
    for (int i = 0; i < 2; i++) {
        gpio_reset_pin(pins[i]);
        gpio_set_level(pins[i], 1);
        gpio_set_direction(pins[i], GPIO_MODE_INPUT_OUTPUT_OD);
        gpio_set_pull_mode(pins[i], GPIO_PULLUP_ONLY);
    }
    s_sw_sda = sda;
    s_sw_scl = scl;
}

static void diagnose(int a, int b)
{
    int la = level_with_pulldown(a), lb = level_with_pulldown(b);
    ESP_LOGW(TAG, "diag: with pull-downs, GPIO%d=%s GPIO%d=%s", a, la ? "HIGH" : "low", b, lb ? "HIGH" : "low");
    if (!la && !lb) ESP_LOGW(TAG, "diag: neither line is pulled up -> display has no power, or neither wire reaches it");
    else if (!la || !lb) ESP_LOGW(TAG, "diag: only one line pulled up -> GPIO%d's wire isn't reaching the display", la ? b : a);
    else ESP_LOGW(TAG, "diag: display is powered and both wires connect");

    for (int o = 0; o < 2; o++) {
        int sda = o ? b : a, scl = o ? a : b;
        for (uint8_t addr = 0x08; addr < 0x78; addr++)
            if (bb_probe(sda, scl, addr)) ESP_LOGW(TAG, "diag: software I2C found device 0x%02X with SDA=%d SCL=%d", addr, sda, scl);
    }
    ESP_LOGW(TAG, "diag: software I2C scan done");

    // Which other pins are being held high? (Touch a wire to 3V3 to find where it lands.)
    static const int pins[] = {1, 2, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 21, 38, 39, 40, 41, 42, 47};
    char list[96] = "";
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        if (level_with_pulldown(pins[i])) {
            char t[8];
            snprintf(t, sizeof(t), " %d", pins[i]);
            strlcat(list, t, sizeof(list));
        }
        gpio_reset_pin(pins[i]);
    }
    ESP_LOGW(TAG, "diag: other GPIOs reading HIGH:%s", list[0] ? list : " none");
}

static int s_pin_a = -1, s_pin_b = -1;

bool oled_ready(void) { return s_dev != NULL || s_sw; }

void oled_retry(void)
{
    static int64_t next;
    if (oled_ready() || s_pin_a < 0 || esp_timer_get_time() < next) return;
    next = esp_timer_get_time() + 2000000;
    oled_init(s_pin_a, s_pin_b);
}

esp_err_t oled_init(int pin_a, int pin_b)
{
    s_pin_a = pin_a;
    s_pin_b = pin_b;
    {
        // The module's own pull-ups run from its VCC pin: if both lines read
        // high against our pull-downs, VCC is connected.
        int la = level_with_pulldown(pin_a), lb = level_with_pulldown(pin_b);
        ESP_LOGI(TAG, "power check: GPIO%d=%s GPIO%d=%s -> %s", pin_a, la ? "HIGH" : "low", pin_b, lb ? "HIGH" : "low",
                 (la && lb) ? "display VCC connected" : "display VCC NOT reaching the module");
    }
    uint8_t addr = 0;
    int sda = pin_a, scl = pin_b;
    // Hardware I2C proved unreliable with this module (weak pull-ups, loose
    // header), so go straight to software I2C. Flip USE_HW_I2C to try it again.
    if (!USE_HW_I2C || !try_bus(sda, scl, &addr)) {
        sda = pin_b;
        scl = pin_a;
        if (!USE_HW_I2C || !try_bus(sda, scl, &addr)) {
            // Hardware I2C failed: try the slower software I2C. Detach the
            // pins from the I2C peripheral first.
            gpio_reset_pin(pin_a);
            gpio_reset_pin(pin_b);
            bb_recover(pin_a, pin_b);
            bb_recover(pin_b, pin_a);
            for (int o = 0; o < 2 && !s_sw; o++) {
                int d = o ? pin_b : pin_a, c = o ? pin_a : pin_b;
                for (uint8_t a = 0x08; a < 0x78 && !s_sw; a++) {
                    if (bb_probe(d, c, a) && (a == 0x3C || a == 0x3D)) {
                        sda = d;
                        scl = c;
                        addr = a;
                        s_sw = true;
                    }
                }
            }
            if (!s_sw) {
                ESP_LOGE(TAG, "no display found on GPIO %d/%d", pin_a, pin_b);
                diagnose(pin_a, pin_b);
                return ESP_ERR_NOT_FOUND;
            }
            sw_setup(sda, scl);
            ESP_LOGI(TAG, "using software I2C");
        }
    }
    ESP_LOGI(TAG, "found on SDA=%d SCL=%d addr=0x%02X", sda, scl, addr);
    s_addr = addr;
    s_sent_valid = false;

    if (!s_sw) {
        i2c_device_config_t dcfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = addr,
            .scl_speed_hz = 100000,
        };
        ESP_ERROR_CHECK(i2c_master_bus_add_device(s_bus, &dcfg, &s_dev));
    }

    static const uint8_t init[] = {
        0xAE,       // display off
        0xD5, 0x80, // clock divide
        0xA8, 0x3F, // multiplex 64
        0xD3, 0x00, // display offset
        0x40,       // start line 0
        0x8D, 0x14, // charge pump on
        0x20, 0x00, // horizontal addressing
        0xA1,       // segment remap
        0xC8,       // COM scan descending
        0xDA, 0x12, // COM pins
        0x81, 0xCF, // contrast
        0xD9, 0xF1, // precharge
        0xDB, 0x40, // VCOMH
        0xA4,       // resume from RAM
        0xA6,       // normal (not inverted)
        0xAF,       // display on
    };
    esp_err_t err = cmds(init, sizeof(init));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "display init failed: %s", esp_err_to_name(err));
        return err;
    }
    // Boot test: whole screen lit for a second, so a dead panel is obvious.
    memset(s_fb, 0xFF, sizeof(s_fb));
    s_sent_valid = false;
    oled_flush();
    ESP_LOGI(TAG, "test pattern (all white) %s", s_sent_valid ? "sent OK" : "FAILED");
    vTaskDelay(pdMS_TO_TICKS(1000));
    oled_clear();
    oled_flush();
    return ESP_OK;
}

void oled_clear(void) { memset(s_fb, 0, sizeof(s_fb)); }

void oled_text(int row, int col, const char *s, bool inverted)
{
    if (row < 0 || row >= OLED_ROWS) return;
    for (; *s && col < OLED_COLS; s++, col++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c > 0x7E) c = '?';
        uint8_t *p = &s_fb[row * OLED_W + col * 6];
        for (int i = 0; i < 5; i++) p[i] = inverted ? (uint8_t)~FONT5X7[c - 0x20][i] : FONT5X7[c - 0x20][i];
        p[5] = inverted ? 0xFF : 0x00;
    }
}

void oled_row_inverted(int row, const char *s)
{
    if (row < 0 || row >= OLED_ROWS) return;
    memset(&s_fb[row * OLED_W], 0xFF, OLED_W);
    oled_text(row, 0, s, true);
}

void oled_flush(void)
{
    if (!oled_ready()) return;
    if (s_sent_valid && memcmp(s_sent, s_fb, sizeof(s_fb)) == 0) return; // nothing changed
    static const uint8_t win[] = {0x21, 0, OLED_W - 1, 0x22, 0, OLED_ROWS - 1};
    cmds(win, sizeof(win));
    static uint8_t buf[1 + sizeof(s_fb)];
    buf[0] = 0x40; // control byte: data stream
    memcpy(buf + 1, s_fb, sizeof(s_fb));
    s_sent_valid = transmit(buf, sizeof(buf)) == ESP_OK;
    memcpy(s_sent, s_fb, sizeof(s_fb));
    if (!s_sent_valid) {
        // Display stopped answering (loose wire?). Drop it; oled_retry() reconnects.
        ESP_LOGW(TAG, "display stopped responding, reconnecting");
        if (s_dev) {
            i2c_master_bus_rm_device(s_dev);
            s_dev = NULL;
        }
        if (s_bus) {
            i2c_del_master_bus(s_bus);
            s_bus = NULL;
        }
        s_sw = false;
    }
}
