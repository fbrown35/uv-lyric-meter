// LVGL objects must be accessed under the LVGL port lock.
#pragma once
#include "lvgl.h"
#include <stdbool.h>

#define ANALOG_METER_THEMES 11

typedef struct analog_meter analog_meter_t;
// The parent owns the widget; deleting it releases the PSRAM scale cache.
analog_meter_t *analog_meter_create(lv_obj_t *parent, int width, int height, const char *channel, int theme);
void analog_meter_update(analog_meter_t *meter, float amplitude, bool peak);
lv_obj_t *analog_meter_object(analog_meter_t *meter);

int analog_meter_theme_count(void);
const char *analog_meter_theme_name(int theme);
// Skins drawn as one wide mono meter instead of an L/R pair.
bool analog_meter_is_single(int theme);
