#include "ptp.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "usb/usb_host.h"

static const char *TAG = "ptp";

#define XFER_SIZE 16384 // multiple of 512 (HS) and 64 (FS) max packet sizes
#define XFER_TIMEOUT_MS 5000

#define PTP_TYPE_COMMAND 1
#define PTP_TYPE_DATA 2
#define PTP_TYPE_RESPONSE 3

#define PTP_OP_GET_DEVICE_INFO 0x1001
#define PTP_OP_OPEN_SESSION 0x1002
#define PTP_OP_CLOSE_SESSION 0x1003
#define PTP_OP_GET_PROP 0x1015
#define PTP_OP_SET_PROP 0x1016

static usb_host_client_handle_t s_client;
static usb_device_handle_t s_dev;
static uint8_t s_iface, s_ep_in, s_ep_out;
static uint16_t s_mps_in, s_mps_out;
static usb_transfer_t *s_xin, *s_xout;
static SemaphoreHandle_t s_done, s_lock;
static TaskHandle_t s_session_task;

static volatile uint8_t s_new_addr;
static volatile bool s_gone;
static volatile cam_state_t s_state = CAM_NONE;
static volatile uint32_t s_gen;
static uint32_t s_tid;
static char s_model[40];
static char s_err[48];

cam_state_t ptp_state(void) { return s_state; }
const char *ptp_model(void) { return s_model; }
const char *ptp_error(void) { return s_err; }
uint32_t ptp_generation(void) { return s_gen; }

static void set_error(const char *msg)
{
    snprintf(s_err, sizeof(s_err), "%s", msg);
    s_state = CAM_ERROR;
    ESP_LOGE(TAG, "%s", msg);
}

// ---------------------------------------------------------------- USB tasks

static void host_lib_task(void *arg)
{
    for (;;) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    }
}

static void client_cb(const usb_host_client_event_msg_t *msg, void *arg)
{
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
        s_new_addr = msg->new_dev.address;
    } else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
        s_gone = true;
    }
}

// Finds the still-image interface (class 6) or, failing that, any interface
// with one bulk IN and one bulk OUT endpoint.
static bool find_endpoints(const usb_config_desc_t *cfg)
{
    const uint8_t *p = (const uint8_t *)cfg;
    int total = cfg->wTotalLength;
    int cur_iface = -1, cur_alt = 0, cur_class = 0;
    int best_iface = -1, best_class = -1;
    uint8_t in = 0, out = 0;
    uint16_t mps_in = 0, mps_out = 0;
    uint8_t cand_in = 0, cand_out = 0;
    uint16_t cand_mps_in = 0, cand_mps_out = 0;

    for (int i = 0; i + 1 < total && p[i] > 0; i += p[i]) {
        uint8_t type = p[i + 1];
        if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE) {
            cur_iface = p[i + 2];
            cur_alt = p[i + 3];
            cur_class = p[i + 5];
            cand_in = cand_out = 0;
        } else if (type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && cur_alt == 0) {
            uint8_t addr = p[i + 2];
            uint8_t attr = p[i + 3] & 0x03;
            uint16_t mps = p[i + 4] | (p[i + 5] << 8);
            if (attr != USB_BM_ATTRIBUTES_XFER_BULK) continue;
            if (addr & 0x80) {
                cand_in = addr;
                cand_mps_in = mps;
            } else {
                cand_out = addr;
                cand_mps_out = mps;
            }
            bool better = best_iface < 0 || (cur_class == 6 && best_class != 6);
            if (cand_in && cand_out && better) {
                best_iface = cur_iface;
                best_class = cur_class;
                in = cand_in;
                out = cand_out;
                mps_in = cand_mps_in;
                mps_out = cand_mps_out;
            }
        }
    }
    if (best_iface < 0) return false;
    s_iface = best_iface;
    s_ep_in = in;
    s_ep_out = out;
    s_mps_in = mps_in;
    s_mps_out = mps_out;
    ESP_LOGI(TAG, "interface %d class %d ep in 0x%02X(%u) out 0x%02X(%u)", s_iface, best_class, in, mps_in, out, mps_out);
    return true;
}

static void open_device(uint8_t addr)
{
    if (s_dev) return;
    if (usb_host_device_open(s_client, addr, &s_dev) != ESP_OK) {
        set_error("USB open failed");
        return;
    }
    const usb_device_desc_t *dd;
    usb_host_get_device_descriptor(s_dev, &dd);
    ESP_LOGI(TAG, "device %04X:%04X attached", dd->idVendor, dd->idProduct);

    const usb_config_desc_t *cfg;
    usb_host_get_active_config_descriptor(s_dev, &cfg);
    if (!find_endpoints(cfg)) {
        set_error("Not a PTP device");
        return;
    }
    if (usb_host_interface_claim(s_client, s_dev, s_iface, 0) != ESP_OK) {
        set_error("USB claim failed");
        return;
    }
    s_state = CAM_OPENING;
    xTaskNotifyGive(s_session_task);
}

static void close_device(void)
{
    if (!s_dev) return;
    xSemaphoreTake(s_lock, pdMS_TO_TICKS(XFER_TIMEOUT_MS * 2));
    usb_host_interface_release(s_client, s_dev, s_iface);
    usb_host_device_close(s_client, s_dev);
    s_dev = NULL;
    s_state = CAM_NONE;
    s_model[0] = 0;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "device detached");
}

static void client_task(void *arg)
{
    usb_host_client_config_t cfg = {
        .is_synchronous = false,
        .max_num_event_msg = 5,
        .async = {.client_event_callback = client_cb, .callback_arg = NULL},
    };
    ESP_ERROR_CHECK(usb_host_client_register(&cfg, &s_client));
    for (;;) {
        usb_host_client_handle_events(s_client, pdMS_TO_TICKS(50));
        if (s_gone) {
            s_gone = false;
            close_device();
        }
        if (s_new_addr) {
            uint8_t a = s_new_addr;
            s_new_addr = 0;
            open_device(a);
        }
    }
}

// ---------------------------------------------------------------- transfers

static void xfer_cb(usb_transfer_t *t) { xSemaphoreGive(s_done); }

static esp_err_t bulk(usb_transfer_t *t, uint8_t ep, size_t len, size_t *actual)
{
    t->device_handle = s_dev;
    t->bEndpointAddress = ep;
    t->callback = xfer_cb;
    t->num_bytes = len;
    t->timeout_ms = XFER_TIMEOUT_MS;
    xSemaphoreTake(s_done, 0); // drain stale completions
    esp_err_t err = usb_host_transfer_submit(t);
    if (err != ESP_OK) return err;
    if (xSemaphoreTake(s_done, pdMS_TO_TICKS(XFER_TIMEOUT_MS + 500)) != pdTRUE) {
        usb_host_endpoint_halt(s_dev, ep);
        usb_host_endpoint_flush(s_dev, ep);
        xSemaphoreTake(s_done, pdMS_TO_TICKS(500));
        usb_host_endpoint_clear(s_dev, ep);
        return ESP_ERR_TIMEOUT;
    }
    if (t->status != USB_TRANSFER_STATUS_COMPLETED) {
        ESP_LOGW(TAG, "transfer on ep 0x%02X status %d", ep, t->status);
        return ESP_FAIL;
    }
    if (actual) *actual = t->actual_num_bytes;
    return ESP_OK;
}

static esp_err_t bulk_in(size_t *actual) { return bulk(s_xin, s_ep_in, XFER_SIZE, actual); }

static inline void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
static inline void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static inline uint16_t get16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static inline uint32_t get32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

// Runs one PTP transaction. Caller holds s_lock.
static esp_err_t transact(uint16_t op, const uint32_t *params, int nparams, const uint8_t *out, size_t out_len,
                          uint8_t *in, size_t in_cap, size_t *in_len, uint16_t *rc)
{
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    uint32_t tid = s_tid++;
    esp_err_t err;

    // Command phase.
    uint8_t *b = s_xout->data_buffer;
    size_t clen = 12 + 4 * nparams;
    put32(b, clen);
    put16(b + 4, PTP_TYPE_COMMAND);
    put16(b + 6, op);
    put32(b + 8, tid);
    for (int i = 0; i < nparams; i++) put32(b + 12 + 4 * i, params[i]);
    if ((err = bulk(s_xout, s_ep_out, clen, NULL)) != ESP_OK) return err;

    // Data-out phase.
    if (out) {
        size_t dlen = 12 + out_len;
        if (dlen > XFER_SIZE) return ESP_ERR_INVALID_SIZE;
        put32(b, dlen);
        put16(b + 4, PTP_TYPE_DATA);
        put16(b + 6, op);
        put32(b + 8, tid);
        memcpy(b + 12, out, out_len);
        if ((err = bulk(s_xout, s_ep_out, dlen, NULL)) != ESP_OK) return err;
        if (dlen % s_mps_out == 0 && (err = bulk(s_xout, s_ep_out, 0, NULL)) != ESP_OK) return err;
    }

    // Data-in phase (optional) followed by the response.
    if (in_len) *in_len = 0;
    for (;;) {
        size_t got = 0;
        if ((err = bulk_in(&got)) != ESP_OK) return err;
        if (got == 0) continue; // zero-length packet terminating a data phase
        if (got < 12) return ESP_ERR_INVALID_RESPONSE;
        const uint8_t *r = s_xin->data_buffer;
        uint32_t total = get32(r);
        uint16_t type = get16(r + 4);
        if (type == PTP_TYPE_DATA) {
            size_t payload = total - 12, copied = 0;
            size_t chunk = got - 12;
            if (in) {
                size_t n = chunk < in_cap ? chunk : in_cap;
                memcpy(in, r + 12, n);
                copied = n;
            }
            size_t received = got;
            while (received < total) {
                if ((err = bulk_in(&got)) != ESP_OK) return err;
                if (got == 0) break;
                if (in && copied < in_cap) {
                    size_t n = got < in_cap - copied ? got : in_cap - copied;
                    memcpy(in + copied, s_xin->data_buffer, n);
                    copied += n;
                }
                received += got;
            }
            if (in_len) *in_len = payload;
            continue;
        }
        if (type == PTP_TYPE_RESPONSE) {
            if (rc) *rc = get16(r + 6);
            return ESP_OK;
        }
        ESP_LOGW(TAG, "unexpected container type %u", type);
    }
}

esp_err_t ptp_get_prop(uint16_t code, uint8_t *buf, size_t cap, size_t *len, uint16_t *rc)
{
    if (s_state != CAM_READY) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint32_t p = code;
    esp_err_t err = transact(PTP_OP_GET_PROP, &p, 1, NULL, 0, buf, cap, len, rc);
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t ptp_set_prop(uint16_t code, const uint8_t *data, size_t len, uint16_t *rc)
{
    if (s_state != CAM_READY) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint32_t p = code;
    esp_err_t err = transact(PTP_OP_SET_PROP, &p, 1, data, len, NULL, 0, NULL, rc);
    xSemaphoreGive(s_lock);
    return err;
}

// ---------------------------------------------------------------- session

// Reads a PTP string (u8 char count incl. NUL, then UTF-16LE) as ASCII.
static size_t read_string(const uint8_t *p, size_t avail, char *out, size_t cap)
{
    if (avail < 1) return avail;
    uint8_t n = p[0];
    size_t need = 1 + 2 * n;
    if (need > avail) return avail;
    size_t o = 0;
    for (int i = 0; i < n && o + 1 < cap; i++) {
        uint16_t c = get16(p + 1 + 2 * i);
        if (c == 0) break;
        out[o++] = (c < 0x80) ? (char)c : '?';
    }
    if (cap) out[o] = 0;
    return need;
}

static size_t skip_array16(const uint8_t *p, size_t avail)
{
    if (avail < 4) return avail;
    size_t need = 4 + 2 * get32(p);
    return need > avail ? avail : need;
}

static void parse_device_info(const uint8_t *d, size_t len)
{
    size_t o = 8; // StandardVersion u16, VendorExtensionID u32, VendorExtensionVersion u16
    char tmp[64];
    if (o > len) return;
    o += read_string(d + o, len - o, tmp, sizeof(tmp)); // VendorExtensionDesc
    o += 2;                                             // FunctionalMode
    for (int i = 0; i < 5 && o < len; i++) o += skip_array16(d + o, len - o); // ops, events, props, capture, image formats
    if (o >= len) return;
    o += read_string(d + o, len - o, tmp, sizeof(tmp)); // Manufacturer
    if (o >= len) return;
    read_string(d + o, len - o, s_model, sizeof(s_model));
}

static void session_task(void *arg)
{
    static uint8_t info[2048];
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        uint16_t rc = 0;
        uint32_t sid = 1;
        s_tid = 0;
        esp_err_t err = transact(PTP_OP_OPEN_SESSION, &sid, 1, NULL, 0, NULL, 0, NULL, &rc);
        if (err == ESP_OK && rc == PTP_RC_SESSION_ALREADY_OPEN) {
            transact(PTP_OP_CLOSE_SESSION, NULL, 0, NULL, 0, NULL, 0, NULL, &rc);
            s_tid = 0;
            err = transact(PTP_OP_OPEN_SESSION, &sid, 1, NULL, 0, NULL, 0, NULL, &rc);
        }
        if (err != ESP_OK || rc != PTP_RC_OK) {
            xSemaphoreGive(s_lock);
            char m[48];
            snprintf(m, sizeof(m), "OpenSession err %d rc 0x%04X", err, rc);
            set_error(m);
            continue;
        }
        size_t n = 0;
        strcpy(s_model, "camera");
        if (transact(PTP_OP_GET_DEVICE_INFO, NULL, 0, NULL, 0, info, sizeof(info), &n, &rc) == ESP_OK && rc == PTP_RC_OK)
            parse_device_info(info, n < sizeof(info) ? n : sizeof(info));
        xSemaphoreGive(s_lock);
        ESP_LOGI(TAG, "session open: %s", s_model);
        s_err[0] = 0;
        s_gen++;
        s_state = CAM_READY;
    }
}

void ptp_start(void)
{
    s_done = xSemaphoreCreateBinary();
    s_lock = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(usb_host_transfer_alloc(XFER_SIZE, 0, &s_xin));
    ESP_ERROR_CHECK(usb_host_transfer_alloc(XFER_SIZE, 0, &s_xout));

    usb_host_config_t host_cfg = {.skip_phy_setup = false, .intr_flags = ESP_INTR_FLAG_LEVEL1};
    ESP_ERROR_CHECK(usb_host_install(&host_cfg));

    xTaskCreate(session_task, "ptp_session", 4096, NULL, 4, &s_session_task);
    xTaskCreate(host_lib_task, "usb_host", 4096, NULL, 6, NULL);
    xTaskCreate(client_task, "usb_client", 4096, NULL, 5, NULL);
}
