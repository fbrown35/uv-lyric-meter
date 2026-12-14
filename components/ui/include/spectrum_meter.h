// 20-band LED spectrum analyzer with falling peak caps and L/R level bars.
// LVGL objects must be accessed under the LVGL port lock.
#pragma once
#include "lvgl.h"
#include "spectrum.h"

#define SPECTRUM_METER_THEMES 4

typedef struct spectrum_meter spectrum_meter_t;
// The parent owns the widget; deleting it releases the PSRAM bitmaps.
spectrum_meter_t *spectrum_meter_create(lv_obj_t *parent, int width, int height, int theme);
// bands_db: analyzer output; level_db: L/R RMS dBFS; ref_db: 0 VU reference (vu_ref).
void spectrum_meter_update(spectrum_meter_t *m, const float bands_db[SPECTRUM_BANDS],
                           const float level_db[2], float ref_db, float dt);
lv_obj_t *spectrum_meter_object(spectrum_meter_t *m);
const char *spectrum_meter_theme_name(int theme);
// Total lit segments (diagnostics).
int spectrum_meter_debug_lit(spectrum_meter_t *m);
