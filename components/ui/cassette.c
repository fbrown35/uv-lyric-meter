#include "cassette.h"

#include "esp_heap_caps.h"
#include "spectrum.h"
#include "ui_font.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LED_MAX 40

typedef struct {
    const char *name;
    uint32_t bg, shell_top, shell_bottom, shell_edge, shell_lip;
    uint32_t label, label_edge, text, text2;
    uint32_t recess, window, window_edge, ruler;
    uint32_t pack, hub, hub_hole, screw, screw_slot, bottom;
    uint32_t led_on, led_off;
} theme_t;

static const theme_t themes[CASSETTE_THEMES] = {
    {"블랙", 0x050505, 0x2C2D31, 0x16171A, 0x4A4B51, 0x37383D,
     0x222327, 0x3C3D43, 0xF4F4F4, 0xD0D0D4,
     0x0F1012, 0x0A0A0C, 0x4A4B51, 0x6A6B70,
     0x3A2618, 0xF2F2F2, 0x18181A, 0x5E5F65, 0x2A2A2E, 0x1B1C1F,
     0xF0A632, 0x2A2114},
    {"클리어", 0x0C0E10, 0xE3E6E9, 0xB2B8BF, 0xF6F8FA, 0xCDD2D7,
     0xF0F1F2, 0xC6CBD0, 0x202224, 0x46494D,
     0x9EA6AE, 0x56606A, 0xE0E4E8, 0xC8CED4,
     0x4A2E1C, 0xFFFFFF, 0x7A828A, 0xA4AAB0, 0x6A7076, 0xC2C8CE,
     0xF0A632, 0x2A2114},
};

struct cassette {
    lv_obj_t *root, *headline, *title, *tint, *pack[2], *spoke[2][3];
    lv_obj_t *leds_obj;
    int led_x[2], led_y0, led_w, lit_n, peak_n;
    lv_point_precise_t pts[2][3][2];
    void *pixels, *overlay;
    const theme_t *t;
    float cx[2], cy, r_min, r_max, hub_r, angle[2], drift;
    int pack_px[2], leds;
    bool spokes_drawn;
    peak_fall_t level;
};

static const peak_fall_cfg_t led_cfg = {0.0f, 0.008f, 1.4f, 0.6f, 2.4f};

const char *cassette_theme_name(int t) { return themes[t >= 0 && t < CASSETTE_THEMES ? t : 0].name; }

static void deleted(lv_event_t *e)
{
    struct cassette *c = lv_event_get_user_data(e);
    free(c->pixels);
    free(c->overlay);
    free(c);
}

static void rect(lv_layer_t *layer, lv_area_t a, uint32_t c1, uint32_t c2, int radius, int border, uint32_t bc)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = radius;
    d.bg_color = lv_color_hex(c1);
    if (c1 != c2) {
        lv_color_t colors[2] = {lv_color_hex(c1), lv_color_hex(c2)};
        lv_grad_init_stops(&d.bg_grad, colors, NULL, NULL, 2);
        lv_grad_vertical_init(&d.bg_grad);
    }
    d.border_width = border;
    d.border_color = lv_color_hex(bc);
    lv_draw_rect(layer, &d, &a);
}

static void outline(lv_layer_t *layer, lv_area_t a, int radius, int width, uint32_t color)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = radius;
    d.bg_opa = LV_OPA_TRANSP;
    d.border_width = width;
    d.border_color = lv_color_hex(color);
    lv_draw_rect(layer, &d, &a);
}

static void circle(lv_layer_t *layer, float x, float y, float r, uint32_t c, int border, uint32_t bc)
{
    rect(layer, (lv_area_t){(int)(x - r), (int)(y - r), (int)(x + r), (int)(y + r)}, c, c, LV_RADIUS_CIRCLE, border, bc);
}

static void ring(lv_layer_t *layer, float x, float y, float r, int width, uint32_t color)
{
    outline(layer, (lv_area_t){(int)(x - r), (int)(y - r), (int)(x + r), (int)(y + r)}, LV_RADIUS_CIRCLE, width, color);
}

static void line(lv_layer_t *layer, float x1, float y1, float x2, float y2, int w, uint32_t c)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1 = (lv_point_precise_t){x1, y1};
    d.p2 = (lv_point_precise_t){x2, y2};
    d.width = w;
    d.color = lv_color_hex(c);
    lv_draw_line(layer, &d);
}

static void triangle(lv_layer_t *layer, float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c)
{
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.p[0] = (lv_point_precise_t){x1, y1};
    d.p[1] = (lv_point_precise_t){x2, y2};
    d.p[2] = (lv_point_precise_t){x3, y3};
    d.color = lv_color_hex(c);
    lv_draw_triangle(layer, &d);
}

static void screw(lv_layer_t *layer, const theme_t *t, float x, float y, float r)
{
    circle(layer, x, y, r, t->screw, 1, t->shell_bottom);
    line(layer, x - r * 0.6f, y, x + r * 0.6f, y, 2, t->screw_slot);
    line(layer, x, y - r * 0.6f, x, y + r * 0.6f, 2, t->screw_slot);
}

static lv_obj_t *box(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *disc(lv_obj_t *parent, int r, uint32_t color, lv_opa_t opa, int border, uint32_t bc)
{
    lv_obj_t *o = box(parent);
    lv_obj_set_size(o, 2 * r, 2 * r);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_border_width(o, border, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(bc), 0);
    return o;
}

static lv_obj_t *text_label(lv_obj_t *parent, int size, uint32_t color, int x, int y, int w)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, ui_font(size), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(l, x, y);
    lv_label_set_text(l, "");
    return l;
}

static void draw_leds(lv_event_t *e)
{
    struct cassette *c = lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t o;
    lv_obj_get_coords(lv_event_get_target_obj(e), &o);
    for (int s = 0; s < 2; s++)
        for (int k = 0; k < c->leds; k++) {
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.radius = 1;
            d.bg_color = lv_color_hex(k < c->lit_n || k == c->peak_n ? c->t->led_on : c->t->led_off);
            int y = o.y1 + c->led_y0 - k * 9;
            lv_area_t a = {o.x1 + c->led_x[s], y, o.x1 + c->led_x[s] + c->led_w - 1, y + 4};
            lv_draw_rect(layer, &d, &a);
        }
}

cassette_t *cassette_create(lv_obj_t *parent, int w, int h, int theme)
{
    if (!parent || w < 500 || h < 260) return NULL;
    struct cassette *c = calloc(1, sizeof(*c));
    if (!c) return NULL;
    const theme_t *t = c->t = &themes[theme >= 0 && theme < CASSETTE_THEMES ? theme : 0];
    size_t size = LV_CANVAS_BUF_SIZE(w, h, 16, LV_DRAW_BUF_STRIDE_ALIGN);
    c->pixels = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!c->pixels) { free(c); return NULL; }

    // Amber LED columns at the far left/right, cassette (100 x 63.8 mm) between.
    const int led_col = 26, side = 70;
    int H = h - 12, W = (int)(H * 1.567f);
    if (W > w - 2 * side - 20) { W = w - 2 * side - 20; H = (int)(W / 1.567f); }
    float x0 = (w - W) / 2.0f, y0 = (h - H) / 2.0f;
#define X(f) (x0 + W * (f))
#define Y(f) (y0 + H * (f))

    c->root = box(parent);
    lv_obj_set_size(c->root, w, h);
    lv_obj_add_event_cb(c->root, deleted, LV_EVENT_DELETE, c);
    lv_obj_t *canvas = lv_canvas_create(c->root);
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_canvas_set_buffer(canvas, c->pixels, w, h, LV_COLOR_FORMAT_RGB565);
    lv_canvas_fill_bg(canvas, lv_color_hex(t->bg), LV_OPA_COVER);
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);

    // Shell, moulded lip and corner screws
    lv_area_t shell = {(int)x0, (int)y0, (int)(x0 + W - 1), (int)(y0 + H - 1)};
    rect(&layer, shell, t->shell_top, t->shell_bottom, H / 18, 2, t->shell_edge);
    outline(&layer, (lv_area_t){(int)X(0.022f), (int)Y(0.035f), (int)X(0.978f), (int)Y(0.965f)}, H / 26, 1, t->shell_lip);
    float sr = H * 0.022f;
    screw(&layer, t, X(0.045f), Y(0.07f), sr);
    screw(&layer, t, X(0.955f), Y(0.07f), sr);
    screw(&layer, t, X(0.045f), Y(0.93f), sr);
    screw(&layer, t, X(0.955f), Y(0.93f), sr);
    screw(&layer, t, X(0.5f), Y(0.80f), sr);

    // Label sticker
    lv_area_t label = {(int)X(0.08f), (int)Y(0.075f), (int)X(0.92f), (int)Y(0.70f)};
    rect(&layer, label, t->label, t->label, 6, 1, t->label_edge);
    lv_canvas_finish_layer(canvas, &layer);

    // Album tint across the right half of the label, fading in from the middle
    c->tint = box(c->root);
    lv_obj_set_pos(c->tint, (label.x1 + label.x2) / 2 - W / 10, label.y1 + 1);
    lv_obj_set_size(c->tint, label.x2 - (label.x1 + label.x2) / 2 + W / 10, lv_area_get_height(&label) - 2);
    lv_obj_set_style_radius(c->tint, 6, 0);
    lv_obj_set_style_bg_opa(c->tint, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_main_opa(c->tint, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_opa(c->tint, LV_OPA_70, 0);
    lv_obj_set_style_bg_grad_dir(c->tint, LV_GRAD_DIR_HOR, 0);
    lv_obj_add_flag(c->tint, LV_OBJ_FLAG_HIDDEN);

    // Everything below draws over the tint, so it lives on a second transparent canvas layer:
    // reel recesses, window, ruler, bottom section.
    c->cy = Y(0.43f);
    c->cx[0] = X(0.285f);
    c->cx[1] = X(0.715f);
    c->hub_r = H * 0.098f;
    c->r_min = c->hub_r * 1.08f;
    c->r_max = (c->cx[1] - c->cx[0]) * 0.47f;

    lv_obj_t *fg = lv_canvas_create(c->root);
    lv_obj_clear_flag(fg, LV_OBJ_FLAG_CLICKABLE);
    // ARGB8888 overlay only over the reel band and bottom section (keeps PSRAM use small)
    int fg_y = (int)(c->cy - c->hub_r * 1.6f), fg_h = h - fg_y;
    size_t fg_size = LV_CANVAS_BUF_SIZE(w, fg_h, 32, LV_DRAW_BUF_STRIDE_ALIGN);
    void *fg_px = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, fg_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (fg_px) {
        lv_canvas_set_buffer(fg, fg_px, w, fg_h, LV_COLOR_FORMAT_ARGB8888);
        lv_obj_set_pos(fg, 0, fg_y);
        lv_canvas_fill_bg(fg, lv_color_black(), LV_OPA_TRANSP);
        lv_canvas_init_layer(fg, &layer);
        float oy = -fg_y; // canvas-local offset
        // Reel recesses
        for (int i = 0; i < 2; i++) circle(&layer, c->cx[i], c->cy + oy, c->hub_r * 1.32f, t->recess, 2, t->shell_lip);
        // Window between the reels with a tape ruler
        float wx1 = c->cx[0] + c->hub_r * 1.45f, wx2 = c->cx[1] - c->hub_r * 1.45f;
        float wy1 = c->cy - c->hub_r * 0.62f, wy2 = c->cy + c->hub_r * 0.62f;
        rect(&layer, (lv_area_t){(int)wx1, (int)(wy1 + oy), (int)wx2, (int)(wy2 + oy)}, t->window, t->window, 4, 2, t->window_edge);
        for (int k = 0; k <= 12; k++) {
            float x = wx1 + (wx2 - wx1) * (0.15f + 0.7f * k / 12);
            float len = (k % 6 == 0) ? (wy2 - wy1) * 0.28f : (wy2 - wy1) * 0.14f;
            line(&layer, x, c->cy + oy - len, x, c->cy + oy + len, 1, t->ruler);
        }
        // Bottom tape-head section: trapezoid with holes
        float by1 = Y(0.76f) + oy, by2 = Y(0.985f) + oy;
        float tx1 = X(0.22f), tx2 = X(0.78f), bx1 = X(0.18f), bx2 = X(0.82f);
        triangle(&layer, tx1, by1, bx1, by2, tx1, by2, t->bottom);
        triangle(&layer, tx2, by1, tx2, by2, bx2, by2, t->bottom);
        rect(&layer, (lv_area_t){(int)tx1, (int)by1, (int)tx2, (int)by2}, t->bottom, t->bottom, 0, 0, 0);
        line(&layer, tx1, by1, tx2, by1, 2, t->shell_edge);
        line(&layer, tx1, by1, bx1, by2, 2, t->shell_edge);
        line(&layer, tx2, by1, bx2, by2, 2, t->shell_edge);
        float hy = Y(0.875f) + oy;
        circle(&layer, X(0.33f), hy, H * 0.028f, t->bg, 1, t->shell_lip);
        circle(&layer, X(0.67f), hy, H * 0.028f, t->bg, 1, t->shell_lip);
        rect(&layer, (lv_area_t){(int)X(0.415f), (int)(hy - H * 0.03f), (int)X(0.445f), (int)(hy + H * 0.03f)}, t->bg, t->bg, 2, 1, t->shell_lip);
        rect(&layer, (lv_area_t){(int)X(0.555f), (int)(hy - H * 0.03f), (int)X(0.585f), (int)(hy + H * 0.03f)}, t->bg, t->bg, 2, 1, t->shell_lip);
        // Concentric rings in the lower corners
        for (int i = 0; i < 2; i++) {
            float rx = X(i ? 0.905f : 0.095f), ry = Y(0.86f) + oy;
            ring(&layer, rx, ry, H * 0.062f, 2, t->shell_lip);
            ring(&layer, rx, ry, H * 0.040f, 2, t->shell_lip);
            circle(&layer, rx, ry, H * 0.016f, t->recess, 0, 0);
        }
        lv_canvas_finish_layer(fg, &layer);
    }
    c->overlay = fg_px; // freed with the widget

    // Tape packs seen through the window: clipped to the window rectangle
    float wx1 = c->cx[0] + c->hub_r * 1.45f, wx2 = c->cx[1] - c->hub_r * 1.45f;
    float wy1 = c->cy - c->hub_r * 0.62f, wy2 = c->cy + c->hub_r * 0.62f;
    lv_obj_t *clip = box(c->root);
    lv_obj_set_pos(clip, (int)wx1 + 2, (int)wy1 + 2);
    lv_obj_set_size(clip, (int)(wx2 - wx1) - 4, (int)(wy2 - wy1) - 4);
    for (int i = 0; i < 2; i++) {
        c->pack[i] = disc(clip, (int)c->r_min, t->pack, LV_OPA_COVER, 0, 0);
        c->pack_px[i] = -1;
    }
    c->cx[0] -= (int)wx1 + 2; // pack coordinates are window-local
    c->cx[1] -= (int)wx1 + 2;
    float pack_cy = c->cy - ((int)wy1 + 2);

    // Hubs: white rim, six spokes, dark centre hole (drawn on top of everything)
    for (int i = 0; i < 2; i++) {
        float hx = c->cx[i] + (int)wx1 + 2;
        int rim = (int)fmaxf(4, c->hub_r * 0.16f);
        lv_obj_t *rim_o = disc(c->root, (int)c->hub_r, t->recess, LV_OPA_COVER, rim, t->hub);
        lv_obj_set_pos(rim_o, (int)(hx - c->hub_r), (int)(c->cy - c->hub_r));
        for (int k = 0; k < 3; k++) {
            lv_obj_t *s = lv_line_create(c->root);
            lv_obj_set_style_line_width(s, (int)fmaxf(4, c->hub_r * 0.16f), 0);
            lv_obj_set_style_line_color(s, lv_color_hex(t->hub), 0);
            c->spoke[i][k] = s;
        }
        int hole = (int)(c->hub_r * 0.26f);
        lv_obj_t *centre = disc(c->root, hole, t->hub_hole, LV_OPA_COVER, 3, t->hub);
        lv_obj_set_pos(centre, (int)hx - hole, (int)c->cy - hole);
    }

    // Text on the label
    int lw = lv_area_get_width(&label) - 40;
    c->headline = text_label(c->root, H > 420 ? 48 : 32, t->text, label.x1 + 20, (int)Y(0.10f), lw);
    c->title = text_label(c->root, H > 420 ? 24 : 14, t->text2, label.x1 + 20, (int)Y(0.585f), lw);

    // Side LED columns
    c->leds = (int)((H * 0.84f) / 9);
    if (c->leds > LED_MAX) c->leds = LED_MAX;
    c->led_w = led_col;
    c->led_y0 = (int)Y(0.90f);
    for (int s = 0; s < 2; s++) {
        int lx = s ? (int)(x0 + W) + (side - led_col) / 2 + 4 : (int)x0 - side + (side - led_col) / 2 - 4;
        c->led_x[s] = lx;
        lv_obj_t *l = text_label(c->root, 14, 0x9A9A9A, lx - 10, (int)Y(0.93f), led_col + 20);
        lv_label_set_text(l, s ? "R" : "L");
    }
    // Both LED columns are drawn by one object; a change invalidates one rectangle per
    // column instead of dozens of tiny objects (LVGL redraws the whole screen past 32).
    c->leds_obj = box(c->root);
    lv_obj_set_size(c->leds_obj, w, h);
    lv_obj_add_event_cb(c->leds_obj, draw_leds, LV_EVENT_DRAW_MAIN, c);
    c->lit_n = 0;
    c->peak_n = -1;
    peak_fall_init(&c->level, 0);
    c->cy = pack_cy;
    cassette_set_text(c, "", "");
    cassette_update(c, 0, false, -120, 0, 0.016f);
    return c;
#undef X
#undef Y
}

void cassette_set_text(cassette_t *c, const char *headline, const char *title_line)
{
    if (!c) return;
    headline = headline ? headline : "";
    title_line = title_line ? title_line : "";
    if (strcmp(lv_label_get_text(c->headline), headline)) lv_label_set_text(c->headline, headline);
    if (strcmp(lv_label_get_text(c->title), title_line)) lv_label_set_text(c->title, title_line);
}

void cassette_set_tint(cassette_t *c, uint32_t rgb)
{
    if (!c) return;
    if (!rgb) {
        lv_obj_add_flag(c->tint, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_set_style_bg_color(c->tint, lv_color_hex(rgb), 0);
    lv_obj_set_style_bg_grad_color(c->tint, lv_color_hex(rgb), 0);
    lv_obj_clear_flag(c->tint, LV_OBJ_FLAG_HIDDEN);
}

void cassette_update(cassette_t *c, float progress, bool playing, float level_db, float ref_db, float dt)
{
    if (!c || !isfinite(dt) || dt < 0) return;
    if (dt > 0.1f) dt = 0.1f;
    if (!(progress >= 0 && progress <= 1)) {
        // Unknown length: let the tape creep across over ~4 minutes, then rewind.
        if (playing) c->drift += dt / 240.0f;
        if (c->drift > 1) c->drift = 0;
        progress = c->drift;
    }
    float span = c->r_max * c->r_max - c->r_min * c->r_min;
    float r[2] = {sqrtf(c->r_min * c->r_min + (1 - progress) * span),
                  sqrtf(c->r_min * c->r_min + progress * span)};
    const float tape_speed = 95.0f; // px/s at the pack surface
    // hubs are positioned in root coordinates; packs in window coordinates
    lv_obj_t *clip = lv_obj_get_parent(c->pack[0]);
    float ox = lv_obj_get_x(clip), oy = lv_obj_get_y(clip);
    for (int i = 0; i < 2; i++) {
        int px = (int)lroundf(r[i]);
        if (px != c->pack_px[i]) {
            lv_obj_set_size(c->pack[i], 2 * px, 2 * px);
            lv_obj_set_pos(c->pack[i], (int)lroundf(c->cx[i]) - px, (int)lroundf(c->cy) - px);
            c->pack_px[i] = px;
        }
        // Both reels turn the same way; the smaller pack spins faster.
        if (playing) c->angle[i] = fmodf(c->angle[i] + tape_speed / r[i] * dt, 6.2831853f);
        if (!playing && c->spokes_drawn) continue; // nothing moved: no redraw
        float hx = c->cx[i] + ox, hy = c->cy + oy;
        float inner = c->hub_r * 0.84f, hole = c->hub_r * 0.30f;
        for (int k = 0; k < 3; k++) {
            float a = c->angle[i] + k * 1.04719755f; // 3 lines -> 6 spokes
            // spokes run from the centre hole to the rim on both sides
            c->pts[i][k][0] = (lv_point_precise_t){hx - cosf(a) * inner, hy - sinf(a) * inner};
            c->pts[i][k][1] = (lv_point_precise_t){hx + cosf(a) * inner, hy + sinf(a) * inner};
            (void)hole;
            lv_line_set_points(c->spoke[i][k], c->pts[i][k], 2);
        }
    }
    c->spokes_drawn = true;

    // Side LEDs
    float target = isfinite(level_db) ? (level_db - (ref_db - 40.0f)) / 46.0f : 0;
    target = target < 0 ? 0 : target > 1 ? 1 : target;
    peak_fall_step(&c->level, &led_cfg, target, dt > 0 ? dt : 0.016f);
    int lit = (int)lroundf(c->level.level * c->leds);
    int peak = (int)lroundf(c->level.peak * c->leds) - 1;
    if (lit != c->lit_n || peak != c->peak_n) {
        int lo = lit < c->lit_n ? lit : c->lit_n, hi = lit > c->lit_n ? lit : c->lit_n;
        if (c->peak_n >= 0 && c->peak_n < lo) lo = c->peak_n;
        if (peak >= 0 && peak < lo) lo = peak;
        if (c->peak_n + 1 > hi) hi = c->peak_n + 1;
        if (peak + 1 > hi) hi = peak + 1;
        c->lit_n = lit;
        c->peak_n = peak;
        lv_area_t o;
        lv_obj_get_coords(c->leds_obj, &o);
        for (int s = 0; s < 2; s++) {
            lv_area_t a = {o.x1 + c->led_x[s], o.y1 + c->led_y0 - (hi - 1) * 9, o.x1 + c->led_x[s] + c->led_w - 1,
                           o.y1 + c->led_y0 - lo * 9 + 4};
            lv_obj_invalidate_area(c->leds_obj, &a);
        }
    }
}

lv_obj_t *cassette_object(cassette_t *c)
{
    return c ? c->root : NULL;
}
