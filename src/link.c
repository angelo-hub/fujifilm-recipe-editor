// The phone app's protocol (fuji-recipe-sync/docs/PROTOCOL.md) over ble.c:
// one JSON request per line, one reply with the same id, progress events for
// slot writes and unsolicited camera events. Runs in its own task so a camera
// write (a few seconds) never blocks the Bluetooth stack. Firmware updates
// (ota.*) stream the new image in base64 pieces, one request each.
#include "link.h"

#include <stdio.h>
#include <string.h>
#include "ble.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fuji.h"
#include "mbedtls/base64.h"
#include "ota.h"
#include "ptp.h"
#include "recipes.h"

static const char *TAG = "link";

#define NUM_SLOTS 3
// Raw bytes per ota.data request: 8 KiB is 10.9 KiB of base64, under ble.c's 16 KiB line limit.
#define OTA_CHUNK 8192

static int s_progress_id; // request id of the slot write in progress

// ---------------------------------------------------------------- camera status

typedef struct {
    const char *state; // none / opening / ready / error / wrong-mode
    char model[40];
    char error[48];
} camera_t;

static camera_t s_cam;
static uint32_t s_cam_gen = UINT32_MAX;
static bool s_mode_ok;

static void camera_status(camera_t *c)
{
    memset(c, 0, sizeof(*c));
    switch (ptp_state()) {
    case CAM_NONE: c->state = "none"; break;
    case CAM_OPENING: c->state = "opening"; break;
    case CAM_ERROR:
        c->state = "error";
        snprintf(c->error, sizeof(c->error), "%s", ptp_error());
        break;
    case CAM_READY:
        // The USB mode only needs checking once per connection.
        if (ptp_generation() != s_cam_gen) {
            s_cam_gen = ptp_generation();
            s_mode_ok = fuji_mode_ok(NULL);
        }
        c->state = s_mode_ok ? "ready" : "wrong-mode";
        snprintf(c->model, sizeof(c->model), "%s", ptp_model());
        break;
    }
}

static cJSON *camera_json(const camera_t *c)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "state", c->state);
    if (c->model[0]) cJSON_AddStringToObject(o, "model", c->model);
    if (c->error[0]) cJSON_AddStringToObject(o, "error", c->error);
    return o;
}

// ---------------------------------------------------------------- sending

static void send_json(cJSON *msg)
{
    char *text = cJSON_PrintUnformatted(msg);
    if (text) {
        ble_send_line(text);
        cJSON_free(text);
    }
    cJSON_Delete(msg);
}

static cJSON *reply_ok(int id)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddNumberToObject(r, "id", id);
    cJSON_AddBoolToObject(r, "ok", true);
    return r;
}

static void reply_error(int id, const char *error)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddNumberToObject(r, "id", id);
    cJSON_AddBoolToObject(r, "ok", false);
    cJSON_AddStringToObject(r, "error", error);
    send_json(r);
}

static void progress(const char *step)
{
    // The app names a few steps itself; the property names pass through.
    const char *token = !strcmp(step, "Backing up") ? "backup" : !strcmp(step, "Name") ? "name"
                        : !strcmp(step, "Verifying") ? "verify" : step;
    cJSON *e = cJSON_CreateObject();
    cJSON_AddNumberToObject(e, "id", s_progress_id);
    cJSON_AddStringToObject(e, "event", "progress");
    cJSON_AddStringToObject(e, "step", token);
    send_json(e);
}

// ---------------------------------------------------------------- ops

// NULL when the camera can take slot reads and writes, else why not.
static const char *camera_unusable(void)
{
    camera_t c;
    camera_status(&c);
    if (!strcmp(c.state, "ready")) return NULL;
    if (!strcmp(c.state, "wrong-mode"))
        return "set the camera's PC Connection Mode to USB RAW CONV./BACKUP RESTORE";
    if (!strcmp(c.state, "opening")) return "the camera is still connecting";
    return "no camera connected to the remote";
}

static cJSON *slot_json(int slot)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "slot", slot);
    fuji_recipe_t r;
    char err[48];
    if (fuji_read_slot(slot, &r, err, sizeof(err)) != ESP_OK) {
        cJSON_AddNullToObject(o, "recipe");
        cJSON_AddStringToObject(o, "error", err);
    } else if (r.film_sim == 0xFFFF || r.film_sim == 0) {
        cJSON_AddNullToObject(o, "recipe"); // empty slot
    } else {
        cJSON_AddItemToObject(o, "recipe", recipe_to_json(&r));
    }
    return o;
}

static void op_hello(int id)
{
    camera_t c;
    camera_status(&c);
    cJSON *r = reply_ok(id);
    cJSON_AddStringToObject(r, "fw", esp_app_get_description()->version);
    cJSON_AddBoolToObject(r, "ota", true);
    cJSON_AddItemToObject(r, "camera", camera_json(&c));
    cJSON *lib = cJSON_AddObjectToObject(r, "library");
    cJSON_AddNumberToObject(lib, "count", recipes_count());
    cJSON_AddNumberToObject(lib, "rev", recipes_rev());
    send_json(r);
}

static void op_library_get(int id)
{
    cJSON *r = reply_ok(id);
    cJSON_AddItemToObject(r, "recipes", recipes_to_json_array());
    cJSON_AddNumberToObject(r, "rev", recipes_rev());
    send_json(r);
}

static void op_library_put(int id, const cJSON *req)
{
    char err[64];
    if (recipes_replace(cJSON_GetObjectItemCaseSensitive(req, "recipes"), err, sizeof(err)) != ESP_OK) {
        reply_error(id, err);
        return;
    }
    cJSON *r = reply_ok(id);
    cJSON_AddNumberToObject(r, "count", recipes_count());
    cJSON_AddNumberToObject(r, "rev", recipes_rev());
    send_json(r);
}

static void op_slots(int id)
{
    const char *why = camera_unusable();
    if (why) {
        reply_error(id, why);
        return;
    }
    cJSON *r = reply_ok(id);
    cJSON *arr = cJSON_AddArrayToObject(r, "slots");
    for (int s = 1; s <= NUM_SLOTS; s++) cJSON_AddItemToArray(arr, slot_json(s));
    send_json(r);
}

static int slot_of(const cJSON *req)
{
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(req, "slot");
    return cJSON_IsNumber(s) && s->valueint >= 1 && s->valueint <= NUM_SLOTS ? s->valueint : 0;
}

static void write_and_reply(int id, int slot, const fuji_recipe_t *recipe)
{
    char err[48] = "";
    s_progress_id = id;
    esp_err_t e = fuji_write_slot(slot, recipe, progress, err, sizeof(err));
    if (e != ESP_OK) {
        ESP_LOGW(TAG, "C%d write failed: %s", slot, err);
        reply_error(id, err[0] ? err : "write failed");
        return;
    }
    cJSON *r = reply_ok(id);
    cJSON_AddNumberToObject(r, "slot", slot);
    cJSON *content = slot_json(slot);
    cJSON *read = cJSON_DetachItemFromObjectCaseSensitive(content, "recipe");
    cJSON_AddItemToObject(r, "recipe", read ? read : cJSON_CreateNull());
    cJSON_Delete(content);
    send_json(r);
}

static void op_slot_write(int id, const cJSON *req)
{
    int slot = slot_of(req);
    fuji_recipe_t recipe;
    const char *why = camera_unusable();
    if (!slot) reply_error(id, "slot must be 1, 2 or 3");
    else if (!recipes_parse(cJSON_GetObjectItemCaseSensitive(req, "recipe"), &recipe)) reply_error(id, "recipe is not valid");
    else if (why) reply_error(id, why);
    else write_and_reply(id, slot, &recipe);
}

static void op_slot_undo(int id, const cJSON *req)
{
    int slot = slot_of(req);
    fuji_recipe_t backup;
    const char *why = camera_unusable();
    if (!slot) reply_error(id, "slot must be 1, 2 or 3");
    else if (!fuji_backup_get(slot, &backup)) reply_error(id, "nothing to undo for this slot");
    else if (why) reply_error(id, why);
    else write_and_reply(id, slot, &backup);
}

// ---------------------------------------------------------------- firmware update

static void op_ota_begin(int id, const cJSON *req)
{
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(req, "size");
    const cJSON *sha = cJSON_GetObjectItemCaseSensitive(req, "sha256");
    char err[64];
    if (!cJSON_IsNumber(size) || !cJSON_IsString(sha)) {
        reply_error(id, "size and sha256 are required");
        return;
    }
    if (ota_begin((size_t)size->valuedouble, sha->valuestring, err, sizeof(err)) != ESP_OK) {
        reply_error(id, err);
        return;
    }
    cJSON *r = reply_ok(id);
    cJSON_AddNumberToObject(r, "chunk", OTA_CHUNK);
    send_json(r);
}

static void op_ota_data(int id, const cJSON *req)
{
    const cJSON *off = cJSON_GetObjectItemCaseSensitive(req, "off");
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(req, "data");
    if (!cJSON_IsNumber(off) || !cJSON_IsString(data)) {
        reply_error(id, "off and data are required");
        return;
    }
    static uint8_t buf[OTA_CHUNK];
    size_t n = 0;
    const char *b64 = data->valuestring;
    if (mbedtls_base64_decode(buf, sizeof(buf), &n, (const unsigned char *)b64, strlen(b64)) != 0) {
        reply_error(id, "data is not base64 or is over the chunk size");
        return;
    }
    char err[64];
    if (ota_write((size_t)off->valuedouble, buf, n, err, sizeof(err)) != ESP_OK) {
        reply_error(id, err);
        return;
    }
    cJSON *r = reply_ok(id);
    cJSON_AddNumberToObject(r, "received", ota_received());
    send_json(r);
}

static void op_ota_end(int id)
{
    char err[64];
    if (ota_finish(err, sizeof(err)) != ESP_OK) {
        reply_error(id, err);
        return;
    }
    send_json(reply_ok(id));
    vTaskDelay(pdMS_TO_TICKS(500)); // let the reply go out
    esp_restart();
}

static void op_ota_abort(int id)
{
    ota_abort();
    send_json(reply_ok(id));
}

static void handle(const char *line)
{
    cJSON *req = cJSON_Parse(line);
    const cJSON *idj = cJSON_GetObjectItemCaseSensitive(req, "id");
    const cJSON *opj = cJSON_GetObjectItemCaseSensitive(req, "op");
    if (!cJSON_IsNumber(idj) || !cJSON_IsString(opj)) {
        ESP_LOGW(TAG, "ignored a line that is not a request");
        cJSON_Delete(req);
        return;
    }
    int id = idj->valueint;
    const char *op = opj->valuestring;
    if (strcmp(op, "ota.data")) ESP_LOGI(TAG, "#%d %s", id, op); // one per 8 KiB: too chatty
    if (!strcmp(op, "hello")) op_hello(id);
    else if (!strcmp(op, "library.get")) op_library_get(id);
    else if (!strcmp(op, "library.put")) op_library_put(id, req);
    else if (!strcmp(op, "slots")) op_slots(id);
    else if (!strcmp(op, "slot.write")) op_slot_write(id, req);
    else if (!strcmp(op, "slot.undo")) op_slot_undo(id, req);
    else if (!strcmp(op, "ota.begin")) op_ota_begin(id, req);
    else if (!strcmp(op, "ota.data")) op_ota_data(id, req);
    else if (!strcmp(op, "ota.end")) op_ota_end(id);
    else if (!strcmp(op, "ota.abort")) op_ota_abort(id);
    else reply_error(id, "unknown op");
    cJSON_Delete(req);
}

// ---------------------------------------------------------------- task

static void link_task(void *arg)
{
    bool was_connected = false;
    for (;;) {
        char *line = ble_next_line(pdMS_TO_TICKS(500));
        if (line) {
            handle(line);
            free(line);
        }
        // Tell the phone when the camera comes or goes.
        bool connected = ble_connected();
        // A half-written image is useless: start over when the phone comes back.
        if (!connected && ota_active()) ota_abort();
        camera_t c;
        camera_status(&c);
        bool changed = strcmp(c.state, s_cam.state ? s_cam.state : "") || strcmp(c.model, s_cam.model);
        if (connected && was_connected && changed) {
            cJSON *e = cJSON_CreateObject();
            cJSON_AddStringToObject(e, "event", "camera");
            cJSON_AddItemToObject(e, "camera", camera_json(&c));
            send_json(e);
        }
        s_cam = c;
        was_connected = connected;
    }
}

void link_start(void)
{
    if (ble_start() != ESP_OK) {
        ESP_LOGE(TAG, "Bluetooth did not start; the phone app cannot connect");
        return;
    }
    xTaskCreate(link_task, "link", 8192, NULL, 4, NULL);
}
