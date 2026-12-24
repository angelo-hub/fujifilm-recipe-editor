#include "buttons.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "btn";

#define POLL_MS 10
#define DEBOUNCE_MS 30
#define REPEAT_DELAY_MS 400
#define REPEAT_RATE_MS 120
#define LONG_PRESS_MS 600

static QueueHandle_t s_q;
static int s_pins[3];

static void post(btn_event_t ev)
{
    static const char *names[] = {"PREV", "NEXT", "OK", "BACK"};
    ESP_LOGI(TAG, "%s", names[ev]);
    xQueueSend(s_q, &ev, 0);
}

static void task(void *arg)
{
    bool stable[3] = {0};    // debounced "pressed" state
    int change_ms[3] = {0};  // time the raw state has differed from stable
    int held_ms[3] = {0};
    int next_repeat[3] = {0};
    bool long_fired = false;

    for (;;) {
        for (int i = 0; i < 3; i++) {
            bool raw = gpio_get_level(s_pins[i]) == 0;
            if (raw != stable[i]) {
                change_ms[i] += POLL_MS;
                if (change_ms[i] >= DEBOUNCE_MS) {
                    stable[i] = raw;
                    change_ms[i] = 0;
                    held_ms[i] = 0;
                    if (raw) {
                        if (i == BTN_OK) {
                            long_fired = false;
                        } else {
                            post((btn_event_t)i);
                            next_repeat[i] = REPEAT_DELAY_MS;
                        }
                    } else if (i == BTN_OK && !long_fired) {
                        post(BTN_OK);
                    }
                }
            } else {
                change_ms[i] = 0;
            }

            if (stable[i]) {
                held_ms[i] += POLL_MS;
                if (i == BTN_OK) {
                    if (!long_fired && held_ms[i] >= LONG_PRESS_MS) {
                        long_fired = true;
                        post(BTN_BACK);
                    }
                } else if (held_ms[i] >= next_repeat[i]) {
                    post((btn_event_t)i);
                    next_repeat[i] += REPEAT_RATE_MS;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void buttons_init(int gpio_prev, int gpio_next, int gpio_ok)
{
    s_pins[BTN_PREV] = gpio_prev;
    s_pins[BTN_NEXT] = gpio_next;
    s_pins[BTN_OK] = gpio_ok;
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << gpio_prev) | (1ULL << gpio_next) | (1ULL << gpio_ok),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&cfg);
    s_q = xQueueCreate(16, sizeof(btn_event_t));
    xTaskCreate(task, "buttons", 3072, NULL, 5, NULL);
}

bool buttons_get(btn_event_t *ev, TickType_t wait) { return xQueueReceive(s_q, ev, wait) == pdTRUE; }
