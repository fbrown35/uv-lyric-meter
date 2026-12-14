#include "spectrum_meter.h"

#include "esp_heap_caps.h"
#include "ui_font.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Layout: a static background canvas holds the dark (unlit) segments and labels;
// a second, hidden canvas holds every segment lit. Each bar is a clipping box
// whose height follows the level and which shows the lit bitmap through it, so
// a frame only redraws the rows that changed. Peak caps are small objects.

#define SEG_H 6
#define SEG_GAP 3
#define SEG_PITCH (SEG_H + SEG_GAP)

typedef struct {
    const char *name;
    uint32_t bg_top, bg_bottom, dim, label;
    bool rainbow, side_bars, grid_all;
    uint32_t lit, lit_top, cap, lr_from, lr_to;
} theme_t;

static const theme_t themes[SPECTRUM_METER_THEMES] = {
    {"모노", 0x050505, 0x050505, 0x1A1A1A, 0x9A9A9A, false, false, false,
     0xC8C8C8, 0xE6E6E6, 0xF2F2F2, 0xB0B0B0, 0xE0E0E0},
    {"레인보우", 0x23201F, 0x0B0B0D, 0x1C1C20, 0xB8B8C0, true, false, false,
     0, 0, 0, 0xF0508C, 0x40A8FF},
    {"그리드", 0x1C1A1C, 0x0A0A0C, 0x24242A, 0xA8A8B0, true, true, true,
     0, 0, 0xFFFFFF, 0xE45CC8, 0xE0E060},
    {"퍼플", 0x14122A, 0x07060F, 0x1A1733, 0x8E8AB8, false, false, false,
     0x4A2FB0, 0xA77BFF, 0x3FE6E0, 0x7A4CFF, 0x42E2E8},
};

struct spectrum_meter {
    lv_obj_t *root, *lit_canvas, *overlay;
    const lv_image_dsc_t *lit;
    void *bg_pixels, *lit_pixels;
    const theme_t *t;
    int w, h;
    // bar area
    int bars_x, bars_y, bars_h, bar_w, bar_gap, segs;
    uint32_t cap_color[SPECTRUM_BANDS];
    int lit_count[SPECTRUM_BANDS], cap_y[SPECTRUM_BANDS];
    peak_fall_t band[SPECTRUM_BANDS];
    // L/R level bars (horizontal rows under the bars, or vertical capsules at the sides)
    int lr_x[2], lr_y[2], lr_len, lr_thick, lr_lit[2];
    peak_fall_t lr[2];
};

static const peak_fall_cfg_t band_cfg = {0.0f, 0.012f, 1.6f, 0.45f, 3.2f};   // normalized 0..1 units
static const peak_fall_cfg_t lr_cfg = {0.0f, 0.008f, 1.2f, 1.0f, 2.4f};

static uint32_t band_color(const theme_t *t, int band, float frac)
{
    if (t->rainbow) {
        // pink -> purple -> blue -> cyan -> green -> yellow across the bands
        float hue = 330.0f - 270.0f * band / (SPECTRUM_BANDS - 1);
        if (hue < 0) hue += 360.0f;
        lv_color_t c = lv_color_hsv_to_rgb((uint16_t)hue, 62, 96);
        return lv_color_to_u32(c) & 0xFFFFFF;
    }
    lv_color_t c = lv_color_mix(lv_color_hex(t->lit_top), lv_color_hex(t->lit), (lv_opa_t)(frac * 255));
    return lv_color_to_u32(c) & 0xFFFFFF;
}

static void rect(lv_layer_t *layer, int x, int y, int w, int h, uint32_t color, int radius)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(color);
    d.radius = radius;
    lv_area_t a = {x, y, x + w - 1, y + h - 1};
    lv_draw_rect(layer, &d, &a);
}

static void *canvas_buffer(lv_obj_t *canvas, int w, int h)
{
    size_t size = LV_CANVAS_BUF_SIZE(w, h, 16, LV_DRAW_BUF_STRIDE_ALIGN);
    void *px = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (px) lv_canvas_set_buffer(canvas, px, w, h, LV_COLOR_FORMAT_RGB565);
    return px;
}

// Draws the segments of every bar and L/R strip, lit or dim.
static void draw_segments(spectrum_meter_t *m, lv_layer_t *layer, bool lit)
{
    const theme_t *t = m->t;
    for (int b = 0; b < SPECTRUM_BANDS && (lit || t->grid_all); b++) {
        int x = m->bars_x + b * (m->bar_w + m->bar_gap);
        for (int s = 0; s < m->segs; s++) {
            int y = m->bars_y + m->bars_h - (s + 1) * SEG_PITCH + SEG_GAP;
            float frac = m->segs > 1 ? (float)s / (m->segs - 1) : 0;
            uint32_t c = lit ? band_color(t, b, frac) : t->dim;
            rect(layer, x, y, m->bar_w, SEG_H, c, 1);
        }
    }
    for (int ch = 0; ch < 2; ch++) {
        if (t->side_bars) {
            // vertical capsule, gradient bottom->top
            if (lit) {
                lv_draw_rect_dsc_t d;
                lv_draw_rect_dsc_init(&d);
                d.radius = m->lr_thick / 2;
                d.bg_color = lv_color_hex(ch ? t->lr_to : t->lr_from);
                d.bg_grad.dir = LV_GRAD_DIR_VER;
                d.bg_grad.stops_count = 2;
                d.bg_grad.stops[0].color = lv_color_hex(0xFFFFFF);
                d.bg_grad.stops[0].opa = LV_OPA_COVER;
                d.bg_grad.stops[0].frac = 0;
                d.bg_grad.stops[1].color = lv_color_hex(ch ? t->lr_to : t->lr_from);
                d.bg_grad.stops[1].opa = LV_OPA_COVER;
                d.bg_grad.stops[1].frac = 90;
                lv_area_t a = {m->lr_x[ch], m->lr_y[ch], m->lr_x[ch] + m->lr_thick - 1, m->lr_y[ch] + m->lr_len - 1};
                lv_draw_rect(layer, &d, &a);
            } else {
                lv_draw_rect_dsc_t d;
                lv_draw_rect_dsc_init(&d);
                d.radius = m->lr_thick / 2 + 3;
                d.bg_opa = LV_OPA_TRANSP;
                d.border_color = lv_color_hex(0x3A3A40);
                d.border_width = 2;
                lv_area_t a = {m->lr_x[ch] - 4, m->lr_y[ch] - 4, m->lr_x[ch] + m->lr_thick + 3, m->lr_y[ch] + m->lr_len + 3};
                lv_draw_rect(layer, &d, &a);
            }
        } else {
            int seg_w = 4, pitch = 7, n = m->lr_len / pitch;
            for (int s = 0; s < n; s++) {
                uint32_t c = t->dim;
                if (lit) {
                    lv_color_t mix = lv_color_mix(lv_color_hex(t->lr_to), lv_color_hex(t->lr_from),
                                                  (lv_opa_t)(255 * s / (n > 1 ? n - 1 : 1)));
                    c = lv_color_to_u32(mix) & 0xFFFFFF;
                }
                rect(layer, m->lr_x[ch] + s * pitch, m->lr_y[ch], seg_w, m->lr_thick, c, 0);
            }
        }
    }
}

static void text(lv_layer_t *layer, int x, int y, int w, const char *s, uint32_t color)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = ui_font(14);
    d.color = lv_color_hex(color);
    d.text = s;
    d.text_local = true;
    d.align = LV_TEXT_ALIGN_CENTER;
    lv_area_t a = {x, y, x + w - 1, y + 20};
    lv_draw_label(layer, &d, &a);
}

static void deleted(lv_event_t *e)
{
    spectrum_meter_t *m = lv_event_get_user_data(e);
    free(m->bg_pixels);
    free(m->lit_pixels);
    free(m);
}

// Draws only `area` of the all-lit bitmap. The layer's clip area is narrowed
// while the draw task is added (lv_draw.h documents this use of _clip_area);
// the tiled image path does NOT crop to its coords and showed every bar lit.
static void blit(lv_layer_t *layer, const spectrum_meter_t *m, const lv_area_t *origin, lv_area_t area)
{
    const lv_area_t *c = &layer->_clip_area;
    lv_area_t clip = {LV_MAX(c->x1, area.x1), LV_MAX(c->y1, area.y1), LV_MIN(c->x2, area.x2),
                      LV_MIN(c->y2, area.y2)};
    if (clip.x1 > clip.x2 || clip.y1 > clip.y2) return;
    lv_area_t saved = layer->_clip_area;
    layer->_clip_area = clip;
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = m->lit;
    lv_area_t full = {origin->x1, origin->y1, origin->x1 + m->w - 1, origin->y1 + m->h - 1};
    lv_draw_image(layer, &d, &full);
    layer->_clip_area = saved;
}

static void draw_overlay(lv_event_t *e)
{
    spectrum_meter_t *m = lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t o;
    lv_obj_get_coords(lv_event_get_target_obj(e), &o);
    const int base = o.y1 + m->bars_y + m->bars_h;
    for (int b = 0; b < SPECTRUM_BANDS; b++) {
        int x = o.x1 + m->bars_x + b * (m->bar_w + m->bar_gap);
        if (m->lit_count[b] > 0)
            blit(layer, m, &o, (lv_area_t){x, base - m->lit_count[b] * SEG_PITCH, x + m->bar_w - 1, base - 1});
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = lv_color_hex(m->cap_color[b]);
        d.radius = 1;
        lv_area_t cap = {x, o.y1 + m->cap_y[b], x + m->bar_w - 1, o.y1 + m->cap_y[b] + 3};
        lv_draw_rect(layer, &d, &cap);
    }
    for (int ch = 0; ch < 2; ch++) {
        int px = m->lr_lit[ch];
        if (px <= 0) continue;
        int x = o.x1 + m->lr_x[ch], y = o.y1 + m->lr_y[ch];
        if (m->t->side_bars)
            blit(layer, m, &o, (lv_area_t){x, y + m->lr_len - px, x + m->lr_thick - 1, y + m->lr_len - 1});
        else
            blit(layer, m, &o, (lv_area_t){x, y, x + px - 1, y + m->lr_thick - 1});
    }
}

static void invalidate(spectrum_meter_t *m, int x1, int y1, int x2, int y2)
{
    lv_area_t o;
    lv_obj_get_coords(m->overlay, &o); // invalidate_area wants absolute coordinates
    lv_area_t a = {o.x1 + x1, o.y1 + y1, o.x1 + x2, o.y1 + y2};
    lv_obj_invalidate_area(m->overlay, &a);
}

const char *spectrum_meter_theme_name(int theme)
{
    return themes[theme >= 0 && theme < SPECTRUM_METER_THEMES ? theme : 0].name;
}

spectrum_meter_t *spectrum_meter_create(lv_obj_t *parent, int w, int h, int theme)
{
    if (!parent || w < 400 || h < 200) return NULL;
    spectrum_meter_t *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->t = &themes[theme >= 0 && theme < SPECTRUM_METER_THEMES ? theme : 0];
    m->w = w;
    m->h = h;
    const theme_t *t = m->t;

    int side = t->side_bars ? 64 : 0;
    int label_h = 24, lr_area = t->side_bars ? 0 : 40;
    m->bars_x = 24 + side;
    m->bars_y = 16;
    int bars_w = w - 2 * m->bars_x;
    m->bar_gap = bars_w / SPECTRUM_BANDS / 5;
    m->bar_w = (bars_w - (SPECTRUM_BANDS - 1) * m->bar_gap) / SPECTRUM_BANDS;
    m->bars_x += (bars_w - (SPECTRUM_BANDS * m->bar_w + (SPECTRUM_BANDS - 1) * m->bar_gap)) / 2;
    int avail = h - m->bars_y - label_h - lr_area - 8;
    m->segs = avail / SEG_PITCH;
    m->bars_h = m->segs * SEG_PITCH;
    if (t->side_bars) {
        m->lr_thick = 14;
        m->lr_len = m->bars_h - 8;
        m->lr_x[0] = 24 + (side - m->lr_thick) / 2;
        m->lr_x[1] = w - 24 - side + (side - m->lr_thick) / 2;
        m->lr_y[0] = m->lr_y[1] = m->bars_y + 4;
    } else {
        m->lr_thick = 6;
        m->lr_len = m->bar_w * SPECTRUM_BANDS + m->bar_gap * (SPECTRUM_BANDS - 1) - 24;
        int ly = m->bars_y + m->bars_h + label_h + 6;
        m->lr_x[0] = m->lr_x[1] = m->bars_x + 24;
        m->lr_y[0] = ly;
        m->lr_y[1] = ly + m->lr_thick + 8;
    }

    m->root = lv_obj_create(parent);
    lv_obj_remove_style_all(m->root);
    lv_obj_set_size(m->root, w, h);
    lv_obj_clear_flag(m->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(m->root, deleted, LV_EVENT_DELETE, m);

    lv_obj_t *bg = lv_canvas_create(m->root);
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_CLICKABLE);
    m->bg_pixels = canvas_buffer(bg, w, h);
    m->lit_canvas = lv_canvas_create(m->root);
    lv_obj_add_flag(m->lit_canvas, LV_OBJ_FLAG_HIDDEN);
    m->lit_pixels = canvas_buffer(m->lit_canvas, w, h);
    if (!m->bg_pixels || !m->lit_pixels) {
        lv_obj_delete(m->root); // frees m via the delete callback
        return NULL;
    }

    lv_layer_t layer;
    lv_canvas_fill_bg(bg, lv_color_hex(t->bg_bottom), LV_OPA_COVER);
    lv_canvas_init_layer(bg, &layer);
    {
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = 14;
        d.bg_color = lv_color_hex(t->bg_top);
        d.bg_grad.dir = LV_GRAD_DIR_VER;
        d.bg_grad.stops_count = 2;
        d.bg_grad.stops[0].color = lv_color_hex(t->bg_top);
        d.bg_grad.stops[0].opa = LV_OPA_COVER;
        d.bg_grad.stops[1].color = lv_color_hex(t->bg_bottom);
        d.bg_grad.stops[1].opa = LV_OPA_COVER;
        d.bg_grad.stops[1].frac = 255;
        lv_area_t a = {0, 0, w - 1, h - 1};
        lv_draw_rect(&layer, &d, &a);
    }
    draw_segments(m, &layer, false);
    for (int b = 0; b < SPECTRUM_BANDS; b++) {
        int x = m->bars_x + b * (m->bar_w + m->bar_gap) - m->bar_gap;
        text(&layer, x, m->bars_y + m->bars_h + 4, m->bar_w + 2 * m->bar_gap, spectrum_band_label[b], t->label);
    }
    if (t->side_bars) {
        text(&layer, m->lr_x[0] - 10, m->lr_y[0] + m->lr_len + 8, m->lr_thick + 20, "L", t->lr_from);
        text(&layer, m->lr_x[1] - 10, m->lr_y[1] + m->lr_len + 8, m->lr_thick + 20, "R", t->lr_to);
    } else {
        text(&layer, m->lr_x[0] - 22, m->lr_y[0] - 7, 16, "L", t->label);
        text(&layer, m->lr_x[1] - 22, m->lr_y[1] - 7, 16, "R", t->label);
    }
    lv_canvas_finish_layer(bg, &layer);

    lv_canvas_fill_bg(m->lit_canvas, lv_color_hex(t->bg_bottom), LV_OPA_COVER);
    lv_canvas_init_layer(m->lit_canvas, &layer);
    draw_segments(m, &layer, true);
    lv_canvas_finish_layer(m->lit_canvas, &layer);
    m->lit = lv_canvas_get_image(m->lit_canvas);
    for (int b = 0; b < SPECTRUM_BANDS; b++) {
        m->cap_color[b] = t->cap ? t->cap : band_color(t, b, 1);
        m->cap_y[b] = m->bars_y + m->bars_h - 4 - SEG_GAP;
        m->lit_count[b] = 0;
        peak_fall_init(&m->band[b], 0);
    }
    for (int ch = 0; ch < 2; ch++) {
        m->lr_lit[ch] = 0;
        peak_fall_init(&m->lr[ch], 0);
    }
    // One object draws every lit bar, cap and L/R strip. Updates invalidate at most one
    // rectangle per bar, so LVGL never falls back to redrawing the whole screen
    // (it does once more than 32 areas are pending in a frame).
    m->overlay = lv_obj_create(m->root);
    lv_obj_remove_style_all(m->overlay);
    lv_obj_clear_flag(m->overlay, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(m->overlay, w, h);
    lv_obj_add_event_cb(m->overlay, draw_overlay, LV_EVENT_DRAW_MAIN, m);
    return m;
}

// Maps dB to 0..1 bar height. Spectrum bands share the energy, so their window
// sits lower than the broadband level window.
static float norm(float db, float lo, float hi)
{
    float v = (db - lo) / (hi - lo);
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

void spectrum_meter_update(spectrum_meter_t *m, const float bands[SPECTRUM_BANDS],
                           const float level[2], float ref, float dt)
{
    if (!m || !bands || !level) return;
    const int base = m->bars_y + m->bars_h;
    for (int b = 0; b < SPECTRUM_BANDS; b++) {
        float target = isfinite(bands[b]) ? norm(bands[b], ref - 42.0f, ref + 3.0f) : 0;
        peak_fall_step(&m->band[b], &band_cfg, target, dt);
        int lit = (int)lroundf(m->band[b].level * m->segs);
        // The cap glides in pixel steps and rests one gap above the lit segments.
        int cy = base - (int)lroundf(m->band[b].peak * m->bars_h) - SEG_GAP - 4;
        int top = base - lit * SEG_PITCH - SEG_GAP - 4;
        if (cy > top) cy = top;
        if (lit == m->lit_count[b] && cy == m->cap_y[b]) continue;
        int old_top = base - m->lit_count[b] * SEG_PITCH, new_top = base - lit * SEG_PITCH;
        int y1 = old_top < new_top ? old_top : new_top;
        int y2 = old_top > new_top ? old_top : new_top;
        int c1 = cy < m->cap_y[b] ? cy : m->cap_y[b], c2 = (cy > m->cap_y[b] ? cy : m->cap_y[b]) + 3;
        if (c1 < y1) y1 = c1;
        if (c2 > y2) y2 = c2;
        int x = m->bars_x + b * (m->bar_w + m->bar_gap);
        m->lit_count[b] = lit;
        m->cap_y[b] = cy;
        invalidate(m, x, y1, x + m->bar_w - 1, y2);
    }
    for (int ch = 0; ch < 2; ch++) {
        float target = isfinite(level[ch]) ? norm(level[ch], ref - 40.0f, ref + 6.0f) : 0;
        peak_fall_step(&m->lr[ch], &lr_cfg, target, dt);
        int px = (int)lroundf(m->lr[ch].level * m->lr_len);
        if (!m->t->side_bars) px = px / 7 * 7; // whole segments only
        if (px == m->lr_lit[ch]) continue;
        int lo = px < m->lr_lit[ch] ? px : m->lr_lit[ch], hi = px > m->lr_lit[ch] ? px : m->lr_lit[ch];
        m->lr_lit[ch] = px;
        if (m->t->side_bars)
            invalidate(m, m->lr_x[ch], m->lr_y[ch] + m->lr_len - hi, m->lr_x[ch] + m->lr_thick - 1,
                       m->lr_y[ch] + m->lr_len - lo);
        else
            invalidate(m, m->lr_x[ch] + lo, m->lr_y[ch], m->lr_x[ch] + hi, m->lr_y[ch] + m->lr_thick - 1);
    }
}

lv_obj_t *spectrum_meter_object(spectrum_meter_t *m)
{
    return m ? m->root : NULL;
}

int spectrum_meter_debug_lit(spectrum_meter_t *m)
{
    int n = 0;
    for (int b = 0; m && b < SPECTRUM_BANDS; b++) n += m->lit_count[b];
    return n;
}
