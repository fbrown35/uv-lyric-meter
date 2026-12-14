// Animated cassette tape: reels turn while music plays, tape moves from the
// left pack to the right one with track progress, amber L/R LED columns at the
// sides. LVGL lock required.
#pragma once
#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

#define CASSETTE_THEMES 2

typedef struct cassette cassette_t;
cassette_t *cassette_create(lv_obj_t *parent, int width, int height, int theme);
// progress: 0..1 through the track, or <0 when unknown (packs drift slowly).
// playing: reels turn only while sound is present. level_db/ref_db drive the side LEDs.
void cassette_update(cassette_t *c, float progress, bool playing, float level_db, float ref_db, float dt);
void cassette_set_text(cassette_t *c, const char *headline, const char *title_line);
// Tints the right half of the label (album art's average colour), 0 = none.
void cassette_set_tint(cassette_t *c, uint32_t rgb);
lv_obj_t *cassette_object(cassette_t *c);
const char *cassette_theme_name(int theme);
