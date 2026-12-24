// The phone app's protocol (fuji-recipe-sync/docs/PROTOCOL.md) over ble.c:
// one JSON request per line, one reply with the same id, progress events for
// slot writes and unsolicited camera events. Runs in its own task so a camera
// write (a few seconds) never blocks the Bluetooth stack.
#include "link.h"

#include <stdio.h>
#include <string.h>
#include "ble.h"
#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fuji.h"
#include "ptp.h"
#include "recipes.h"

static const char *TAG = "link";

#define FW_VERSION "0.2.0"
#define NUM_SLOTS 3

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
    cJSON_AddStringToObject(r, "fw", FW_VERSION);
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
    ESP_LOGI(TAG, "#%d %s", id, op);
    if (!strcmp(op, "hello")) op_hello(id);
    else if (!strcmp(op, "library.get")) op_library_get(id);
    else if (!strcmp(op, "library.put")) op_library_put(id, req);
    else if (!strcmp(op, "slots")) op_slots(id);
    else if (!strcmp(op, "slot.write")) op_slot_write(id, req);
    else if (!strcmp(op, "slot.undo")) op_slot_undo(id, req);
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
