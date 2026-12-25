// Recipe library. The phone app replaces it over Bluetooth (stored in NVS);
// until then it is data/recipes.json, embedded in the firmware.
#pragma once
#include "cJSON.h"
#include "fuji.h"

#define RECIPES_MAX 32

int recipes_load(void);
int recipes_count(void);
const fuji_recipe_t *recipes_get(int i);

// Bumped on every replace; persisted, so the app can tell the list changed.
uint32_t recipes_rev(void);

// Parses one recipe in the recipes.json shape. false when the film is unknown or
// a field is malformed.
bool recipes_parse(const cJSON *o, fuji_recipe_t *out);

// Validates and stores a new list (a JSON array of recipes). On success the
// menu shows it right away and it survives a reboot.
esp_err_t recipes_replace(const cJSON *array, char *err, size_t errlen);

// The current list as a JSON array, in the shape the app sent it. Caller frees.
cJSON *recipes_to_json_array(void);

// A recipe (e.g. read from a camera slot) in the recipes.json shape. Caller frees.
cJSON *recipe_to_json(const fuji_recipe_t *r);
