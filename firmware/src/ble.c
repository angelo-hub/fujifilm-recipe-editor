// Bluetooth LE peripheral for the phone app: the Fuji Link service
// (fuji-recipe-sync/docs/PROTOCOL.md). Newline-delimited JSON in both
// directions: the phone writes chunks to RX, we notify chunks on TX.
#include "ble.h"

#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "ble";

#define DEVICE_NAME "Fuji Remote"
#define LINE_MAX (16 * 1024)

// f0f1e000-5c1d-4d8e-9a3b-1f2e3d4c5b6a, little-endian.
#define UUID_BYTES(b12) 0x6a, 0x5b, 0x4c, 0x3d, 0x2e, 0x1f, 0x3b, 0x9a, 0x8e, 0x4d, 0x1d, 0x5c, b12, 0xe0, 0xf1, 0xf0
static const ble_uuid128_t SVC_UUID = BLE_UUID128_INIT(UUID_BYTES(0x00));
static const ble_uuid128_t RX_UUID = BLE_UUID128_INIT(UUID_BYTES(0x01));
static const ble_uuid128_t TX_UUID = BLE_UUID128_INIT(UUID_BYTES(0x02));

static uint8_t s_addr_type;
static uint16_t s_tx_handle;
static volatile uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static volatile bool s_subscribed;

static char *s_rx;      // line being received
static size_t s_rx_len;
static bool s_rx_overflow;
static QueueHandle_t s_lines; // char* (malloc'd), consumed by ble_next_line()
static SemaphoreHandle_t s_tx_lock;

static void advertise(void);

bool ble_connected(void) { return s_conn != BLE_HS_CONN_HANDLE_NONE && s_subscribed; }

// ---------------------------------------------------------------- receive

static void rx_bytes(const uint8_t *data, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (data[i] == '\n') {
            if (!s_rx_overflow && s_rx_len > 0) {
                char *line = malloc(s_rx_len + 1);
                if (line) {
                    memcpy(line, s_rx, s_rx_len);
                    line[s_rx_len] = 0;
                    if (xQueueSend(s_lines, &line, 0) != pdTRUE) free(line);
                }
            } else if (s_rx_overflow) {
                ESP_LOGW(TAG, "dropped a line longer than %d bytes", LINE_MAX);
            }
            s_rx_len = 0;
            s_rx_overflow = false;
        } else if (s_rx_len < LINE_MAX) {
            s_rx[s_rx_len++] = (char)data[i];
        } else {
            s_rx_overflow = true;
        }
    }
}

char *ble_next_line(TickType_t wait)
{
    char *line = NULL;
    return xQueueReceive(s_lines, &line, wait) == pdTRUE ? line : NULL;
}

static int chr_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    uint8_t buf[256];
    uint16_t total = OS_MBUF_PKTLEN(ctxt->om), off = 0;
    while (off < total) {
        uint16_t n = total - off > sizeof(buf) ? sizeof(buf) : total - off;
        if (os_mbuf_copydata(ctxt->om, off, n, buf) != 0) return BLE_ATT_ERR_UNLIKELY;
        rx_bytes(buf, n);
        off += n;
    }
    return 0;
}

static const struct ble_gatt_svc_def SERVICES[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &SVC_UUID.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = &RX_UUID.u,
                    .access_cb = chr_access,
                    .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
                },
                {
                    .uuid = &TX_UUID.u,
                    .access_cb = chr_access,
                    .val_handle = &s_tx_handle,
                    .flags = BLE_GATT_CHR_F_NOTIFY,
                },
                {0},
            },
    },
    {0},
};

// ---------------------------------------------------------------- send

esp_err_t ble_send_line(const char *line)
{
    if (!ble_connected()) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    uint16_t conn = s_conn;
    size_t mtu = ble_att_mtu(conn);
    size_t chunk = mtu > 3 ? mtu - 3 : 20;
    size_t len = strlen(line);
    esp_err_t result = ESP_OK;
    // The line, then its newline, in MTU-sized notifications.
    for (size_t off = 0; off <= len && result == ESP_OK;) {
        size_t n = len + 1 - off < chunk ? len + 1 - off : chunk;
        uint8_t buf[512];
        if (n > sizeof(buf)) n = sizeof(buf);
        for (size_t i = 0; i < n; i++) buf[i] = off + i < len ? (uint8_t)line[off + i] : '\n';
        int tries = 0;
        for (;;) {
            if (s_conn != conn) {
                result = ESP_ERR_INVALID_STATE;
                break;
            }
            struct os_mbuf *om = ble_hs_mbuf_from_flat(buf, n);
            int rc = om ? ble_gatts_notify_custom(conn, s_tx_handle, om) : BLE_HS_ENOMEM;
            if (rc == 0) break;
            // Out of buffers: the controller has not sent the last ones yet.
            if (++tries > 50) {
                ESP_LOGW(TAG, "notify failed: %d", rc);
                result = ESP_FAIL;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        off += n;
    }
    xSemaphoreGive(s_tx_lock);
    return result;
}

// ---------------------------------------------------------------- GAP

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status == 0) {
            s_conn = ev->connect.conn_handle;
            s_rx_len = 0;
            s_rx_overflow = false;
            ESP_LOGI(TAG, "phone connected");
        } else {
            advertise();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "phone disconnected (reason %d)", ev->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        s_subscribed = false;
        advertise();
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (ev->subscribe.attr_handle == s_tx_handle) {
            s_subscribed = ev->subscribe.cur_notify;
            ESP_LOGI(TAG, "phone %s notifications", s_subscribed ? "subscribed to" : "unsubscribed from");
        }
        break;
    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "MTU %d", ev->mtu.value);
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;
    default:
        break;
    }
    return 0;
}

static void advertise(void)
{
    // Advertising data: flags + the 128-bit service UUID (what the app filters on).
    struct ble_hs_adv_fields adv = {0};
    adv.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv.uuids128 = &SVC_UUID;
    adv.num_uuids128 = 1;
    adv.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&adv);
    if (rc != 0) ESP_LOGE(TAG, "adv fields: %d", rc);

    // Scan response: the name (no room for it next to a 128-bit UUID).
    struct ble_hs_adv_fields rsp = {0};
    rsp.name = (const uint8_t *)DEVICE_NAME;
    rsp.name_len = strlen(DEVICE_NAME);
    rsp.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp);
    if (rc != 0) ESP_LOGE(TAG, "scan response: %d", rc);

    struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
    };
    rc = ble_gap_adv_start(s_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGE(TAG, "advertise: %d", rc);
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_addr_type);
    ESP_LOGI(TAG, "advertising as \"%s\"", DEVICE_NAME);
    advertise();
}

static void on_reset(int reason) { ESP_LOGW(TAG, "host reset: %d", reason); }

static void host_task(void *arg)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t ble_start(void)
{
    s_rx = malloc(LINE_MAX);
    s_lines = xQueueCreate(4, sizeof(char *));
    s_tx_lock = xSemaphoreCreateMutex();
    if (!s_rx || !s_lines || !s_tx_lock) return ESP_ERR_NO_MEM;

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble init: %s", esp_err_to_name(err));
        return err;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_gatts_count_cfg(SERVICES);
    if (rc == 0) rc = ble_gatts_add_svcs(SERVICES);
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT setup: %d", rc);
        return ESP_FAIL;
    }
    ble_svc_gap_device_name_set(DEVICE_NAME);
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}
