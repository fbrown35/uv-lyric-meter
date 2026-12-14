#include "analog_meter.h"
#include "ui_font.h"
#include "esp_heap_caps.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Each skin is a cached canvas (face, scale, labels) plus a needle line and a
// few small objects drawn over it (pivot cap, bottom strip). Only the needle
// region is redrawn per frame.

enum { FACE_RECT, FACE_ROUND, FACE_DOME, FACE_NONE };
enum { CAP_NONE, CAP_DOME, CAP_SILVER, CAP_BLACK };
enum { LBL_FULL, LBL_SPARSE, LBL_NONE };

typedef struct {
    const char *name;
    uint8_t shape;
    uint32_t bg, bezel_out, bezel_in;
    int bezel_w, corner;
    uint32_t face_c, face_e;   // radial: centre -> edge (or top -> bottom when vgrad)
    bool vgrad;
    uint32_t scale, over, needle;
    int needle_w;
    float pivot_y, radius, sweep; // pivot in fractions of h, radius in fractions of h, sweep in degrees
    int arc_w;
    bool over_band;            // thick red band on the overload part of the arc
    uint8_t labels;
    const char *top_center, *top_left, *top_right, *center;
    bool strip;                // dark strip along the bottom with the channel name
    uint32_t strip_color;
    uint8_t cap;
    uint32_t lamp;             // glow below the face, 0 = none
    bool end_dots;
    bool single;               // one wide meter instead of L/R pair
    bool bar;                  // straight horizontal scale bar, pivot at the bottom edge
} skin_t;

static const skin_t skins[ANALOG_METER_THEMES] = {
    // 0 amber backlit, brass bezel, dark pivot dome
    {"앰버", FACE_RECT, 0x0A0806, 0x8C6A3E, 0x3A2A18, 14, 10, 0xFFF0A0, 0xE5A73A, false,
     0x1E1A14, 0xC22A1E, 0xC0281C, 3, 1.02f, 0.70f, 92, 2, true, LBL_FULL, "VU", NULL, NULL, NULL,
     false, 0, CAP_DOME, 0, false, false, false},
    // 1 black minimal arc, orange ticks
    {"블랙 아크", FACE_NONE, 0x050505, 0, 0, 0, 0, 0x050505, 0x050505, false,
     0xE8E8E8, 0xFF6A1A, 0xF2F2F2, 2, 0.74f, 0.52f, 150, 2, false, LBL_NONE, NULL, NULL, NULL, "dB",
     false, 0, CAP_NONE, 0, true, false, false},
    // 2 cream wide panel, black frame, pivot hidden below
    {"크림 패널", FACE_RECT, 0x050505, 0x2C2C2C, 0x161616, 16, 6, 0xFFF6DC, 0xE9D9AE, false,
     0x24201A, 0xC8301E, 0xB0281C, 2, 1.55f, 1.25f, 56, 2, true, LBL_SPARSE, NULL, "VU", "dB", NULL,
     true, 0xEDE0BC, CAP_NONE, 0, false, false, false},
    // 3 blue glass dome, chrome rim
    {"블루 돔", FACE_DOME, 0x060A10, 0xE8EEF2, 0x6E7C88, 8, 0, 0xF6FDFF, 0x6CC2EC, false,
     0x14222C, 0xD2382A, 0xD23426, 4, 0.94f, 0.66f, 110, 2, true, LBL_NONE, NULL, NULL, NULL, "dB",
     false, 0, CAP_SILVER, 0, false, false, false},
    // 4 cyan backlit with blue lamp
    {"시안", FACE_RECT, 0x04080C, 0x1A2630, 0x0C141A, 12, 8, 0xB8F4FF, 0x22A6C8, false,
     0x0E2A34, 0xD4402C, 0x20282C, 3, 1.05f, 0.72f, 90, 2, true, LBL_FULL, NULL, NULL, NULL, "dB",
     false, 0, CAP_NONE, 0x3C7CFF, false, false, false},
    // 5 dark round, bronze rim, white overload
    {"라운드", FACE_ROUND, 0x050505, 0xA88060, 0x3C2C20, 8, 0, 0x2A2A2A, 0x101010, false,
     0xE6E6E6, 0xFFFFFF, 0xE04A3A, 2, 0.62f, 0.36f, 110, 2, true, LBL_FULL, NULL, NULL, NULL, "dB",
     false, 0, CAP_SILVER, 0, false, false, false},
    // 6 dark square, green needle
    {"그린 니들", FACE_RECT, 0x050505, 0x3A3A3A, 0x101010, 6, 22, 0x262626, 0x0C0C0C, false,
     0xE8E8E8, 0xE0382A, 0x2CE07A, 3, 0.92f, 0.62f, 100, 1, true, LBL_FULL, NULL, NULL, NULL, "dB",
     false, 0, CAP_SILVER, 0, false, false, false},
    // 7 warm peach, straight black scale bar, red overload, black half-disc pivot
    {"피치", FACE_NONE, 0xFBF3EA, 0, 0, 0, 0, 0xF2BE84, 0xFBF4EC, true,
     0x141414, 0xE5392A, 0x101010, 3, 1.0f, 1.0f, 0, 10, true, LBL_FULL, NULL, NULL, NULL, "dB",
     false, 0, CAP_BLACK, 0, false, false, true},
    // 8 light grey, straight black scale bar, white overload
    {"라이트", FACE_NONE, 0xDAD8D0, 0, 0, 0, 0, 0xDEDCD4, 0xD2D0C8, true,
     0x141414, 0xFFFFFF, 0x2A2A2A, 3, 1.0f, 1.0f, 0, 10, true, LBL_FULL, NULL, NULL, NULL, "dB",
     false, 0, CAP_BLACK, 0, false, false, true},
    // 9 single big green arc (mono)
    {"그린 아크", FACE_NONE, 0x030806, 0, 0, 0, 0, 0x0C2A18, 0x030806, false,
     0xD8F0E0, 0xFFFFFF, 0x2CE07A, 4, 1.02f, 0.86f, 120, 3, false, LBL_SPARSE, NULL, NULL, NULL, "dB",
     false, 0, CAP_NONE, 0, false, true, false},
    // 10 dark gauge with orange end ticks
    {"오렌지", FACE_NONE, 0x0A0A0A, 0, 0, 0, 0, 0x161616, 0x0A0A0A, false,
     0x9A9A9A, 0xFF7A1A, 0xF0F0F0, 2, 0.78f, 0.56f, 140, 3, false, LBL_NONE, NULL, NULL, NULL, "dB",
     false, 0, CAP_NONE, 0, true, false, false},
};

struct analog_meter {
    lv_obj_t *root, *needle, *shadow, *peak;
    lv_point_precise_t points[2], shadow_points[2];
    float bar_y;
    void *pixels;
    int width, height;
    const skin_t *s;
    float px, py, r, sweep;
};

int analog_meter_theme_count(void) { return ANALOG_METER_THEMES; }
const char *analog_meter_theme_name(int t) { return skins[t >= 0 && t < ANALOG_METER_THEMES ? t : 0].name; }
bool analog_meter_is_single(int t) { return t >= 0 && t < ANALOG_METER_THEMES && skins[t].single; }

static void deleted(lv_event_t *e)
{
    analog_meter_t *m = lv_event_get_user_data(e);
    free(m->pixels);
    free(m);
}

// amplitude: linear, 1.0 = 0 VU, 1.4125 = +3 VU (full scale)
static float angle_of(const analog_meter_t *m, float amplitude)
{
    return (270.0f - m->sweep / 2 + m->sweep * amplitude / 1.412538f) * 0.01745329252f;
}

static lv_point_precise_t at(const analog_meter_t *m, float amplitude, float radius)
{
    float a = angle_of(m, amplitude);
    return (lv_point_precise_t){m->px + cosf(a) * radius, m->py + sinf(a) * radius};
}

static void text(lv_layer_t *layer, int cx, int cy, const char *value, uint32_t color, int size)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = ui_font(size);
    d.color = lv_color_hex(color);
    d.text = value;
    d.text_local = true;
    d.align = LV_TEXT_ALIGN_CENTER;
    lv_area_t area = {cx - 60, cy - size * 2 / 3, cx + 59, cy + size};
    lv_draw_label(layer, &d, &area);
}

static void fill(lv_layer_t *layer, lv_area_t a, uint32_t c1, uint32_t c2, int radius, int mode,
                 int32_t gx, int32_t gy)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = radius;
    d.bg_color = lv_color_hex(c1);
    if (c1 != c2) {
        lv_color_t colors[2] = {lv_color_hex(c1), lv_color_hex(c2)};
        lv_grad_init_stops(&d.bg_grad, colors, NULL, NULL, 2);
        if (mode == 1) {
            lv_grad_vertical_init(&d.bg_grad);
        } else {
            lv_grad_radial_init(&d.bg_grad, gx, gy, lv_pct(100), lv_pct(100), LV_GRAD_EXTEND_PAD);
        }
    }
    lv_draw_rect(layer, &d, &a);
}

static void line(lv_layer_t *layer, lv_point_precise_t a, lv_point_precise_t b, int w, uint32_t c)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1 = a;
    d.p2 = b;
    d.width = w;
    d.color = lv_color_hex(c);
    d.round_start = d.round_end = 0;
    lv_draw_line(layer, &d);
}

// Light comes from the upper left: shadows fall right and down.
#define SHADOW_DX 4
#define SHADOW_DY 6
static void arc_ex(lv_layer_t *layer, const analog_meter_t *m, float r, int w, float a0, float a1, uint32_t c,
                   int dx, int dy, lv_opa_t opa)
{
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center = (lv_point_t){(int32_t)m->px + dx, (int32_t)m->py + dy};
    d.radius = (uint16_t)r;
    d.width = w;
    d.color = lv_color_hex(c);
    d.opa = opa;
    d.start_angle = a0 * 57.2957795f;
    d.end_angle = a1 * 57.2957795f;
    lv_draw_arc(layer, &d);
}

static void line_opa(lv_layer_t *layer, lv_point_precise_t a, lv_point_precise_t b, int w, uint32_t c, lv_opa_t opa)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1 = a;
    d.p2 = b;
    d.width = w;
    d.color = lv_color_hex(c);
    d.opa = opa;
    lv_draw_line(layer, &d);
}

static void band(lv_layer_t *layer, lv_area_t a, uint32_t c, lv_opa_t top_opa, lv_opa_t bottom_opa, int radius)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = radius;
    lv_color_t colors[2] = {lv_color_hex(c), lv_color_hex(c)};
    lv_opa_t opas[2] = {top_opa, bottom_opa};
    lv_grad_init_stops(&d.bg_grad, colors, opas, NULL, 2);
    lv_grad_vertical_init(&d.bg_grad);
    d.bg_color = colors[0];
    lv_draw_rect(layer, &d, &a);
}

static void outline_rect(lv_layer_t *layer, lv_area_t a, uint32_t c)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP;
    d.border_width = 1;
    d.border_color = lv_color_hex(c);
    d.radius = 2;
    lv_draw_rect(layer, &d, &a);
}

// x where the needle ray for `amplitude` crosses the horizontal line y
static float ray_x(const analog_meter_t *m, float amplitude, float y)
{
    float a = angle_of(m, amplitude);
    return m->px + cosf(a) * (y - m->py) / sinf(a);
}

static void arc(lv_layer_t *layer, const analog_meter_t *m, float r, int w, float a0, float a1, uint32_t c)
{
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center = (lv_point_t){(int32_t)m->px, (int32_t)m->py};
    d.radius = (uint16_t)r;
    d.width = w;
    d.color = lv_color_hex(c);
    d.start_angle = a0 * 57.2957795f;
    d.end_angle = a1 * 57.2957795f;
    lv_draw_arc(layer, &d);
}

analog_meter_t *analog_meter_create(lv_obj_t *parent, int w, int h, const char *channel, int theme)
{
    if (!parent || w < 320 || h < 220 || w > 1280 || h > 800) return NULL;
    analog_meter_t *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    size_t size = LV_CANVAS_BUF_SIZE(w, h, 16, LV_DRAW_BUF_STRIDE_ALIGN);
    m->pixels = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!m->pixels) { free(m); return NULL; }
    if (theme < 0 || theme >= ANALOG_METER_THEMES) theme = 0;
    const skin_t *s = m->s = &skins[theme];
    m->sweep = s->sweep;
    m->width = w;
    m->height = h;

    // Face area: keep classic meter proportions inside the given box.
    lv_area_t face = {0, 0, w - 1, h - 1};
    if (s->shape == FACE_ROUND) {
        int d = (w < h ? w : h) - 8;
        face = (lv_area_t){(w - d) / 2, (h - d) / 2, (w - d) / 2 + d - 1, (h - d) / 2 + d - 1};
    } else if (s->shape == FACE_DOME) {
        // Upper half of a circle on a flat base; face is the full circle's box.
        int R = (w - 16) / 2, base = 20;
        if (R > h - base - 12) R = h - base - 12;
        int base_y = (h - (R + base)) / 2 + R;
        face = (lv_area_t){w / 2 - R, base_y - R, w / 2 + R - 1, base_y + R - 1};
    } else if (s->shape == FACE_RECT) {
        int fw = w - 12, fh = h - 12;
        if (fh > fw * 0.62f) fh = (int)(fw * 0.62f);
        face = (lv_area_t){(w - fw) / 2, (h - fh) / 2, (w - fw) / 2 + fw - 1, (h - fh) / 2 + fh - 1};
    }
    int fw = lv_area_get_width(&face), fh = lv_area_get_height(&face);
    lv_area_t inner = {face.x1 + s->bezel_w, face.y1 + s->bezel_w, face.x2 - s->bezel_w, face.y2 - s->bezel_w};
    int ih = lv_area_get_height(&inner);
    int strip_h = s->strip ? ih / 7 : 0;
    m->px = (inner.x1 + inner.x2) / 2.0f;
    m->py = inner.y1 + s->pivot_y * (ih - strip_h);
    m->r = s->radius * (ih - strip_h);
    if (s->shape == FACE_ROUND) { m->py = face.y1 + fh * s->pivot_y; m->r = fh * s->radius; }
    if (s->shape == FACE_DOME) { m->py = (face.y1 + face.y2) / 2.0f - 8; m->r = (fw / 2.0f) * 0.74f; }
    // Keep the outermost labels (e.g. "+3") inside the face: shrink the scale
    // radius until the scale end plus its label fits horizontally.
    {
        float half = (s->shape == FACE_NONE ? w : lv_area_get_width(&inner)) / 2.0f - 12;
        float label_room = s->labels == LBL_NONE ? 20.0f : (m->r > 260 ? 64.0f : 46.0f);
        float reach = sinf(m->sweep / 2 * 0.01745329252f);
        if (!s->bar && reach > 0.05f && (m->r + label_room) * reach > half) m->r = half / reach - label_room;
    }
    if (s->bar) {
        // Pivot just inside the bottom edge; the scale bar spans ~84% of the width.
        m->px = w / 2.0f;
        m->py = h - 4.0f;
        m->bar_y = h * 0.42f;
        m->r = m->py - m->bar_y;
        m->sweep = 2.0f * atanf(0.40f * w / m->r) * 57.2957795f;
    }

    m->root = lv_obj_create(parent);
    lv_obj_remove_style_all(m->root);
    lv_obj_set_size(m->root, w, h);
    lv_obj_clear_flag(m->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(m->root, deleted, LV_EVENT_DELETE, m);
    lv_obj_t *canvas = lv_canvas_create(m->root);
    lv_canvas_set_buffer(canvas, m->pixels, w, h, LV_COLOR_FORMAT_RGB565);
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_canvas_fill_bg(canvas, lv_color_hex(s->bg), LV_OPA_COVER);
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);

    // Face and bezel
    if (s->shape == FACE_NONE) {
        fill(&layer, (lv_area_t){0, 0, w - 1, h - 1}, s->face_c, s->face_e, 18, s->vgrad ? 1 : 2,
             lv_pct(50), lv_pct(80));
        if (s->bar) {
            // faint printed lines across the lower face, and a soft vignette at the top
            for (int y = (int)(h * 0.80f); y < h - 6; y += 6)
                line_opa(&layer, (lv_point_precise_t){w * 0.06f, y}, (lv_point_precise_t){w * 0.94f, y}, 1,
                         0xFFFFFF, LV_OPA_50);
            band(&layer, (lv_area_t){0, 0, w - 1, h / 6}, 0x000000, LV_OPA_20, LV_OPA_TRANSP, 18);
        }
    } else {
        int radius = s->shape == FACE_ROUND || s->shape == FACE_DOME ? LV_RADIUS_CIRCLE : s->corner;
        if (s->lamp) {
            lv_area_t glow = {face.x1 + fw / 5, face.y2 - 10, face.x2 - fw / 5, face.y2 + 26};
            fill(&layer, glow, s->lamp, s->bg, 40, 2, lv_pct(50), lv_pct(30));
        }
        fill(&layer, face, s->bezel_out, s->bezel_in, radius, 1, 0, 0);
        int ir = s->shape == FACE_ROUND || s->shape == FACE_DOME ? LV_RADIUS_CIRCLE : s->corner / 2;
        // Dome: backlight glows from the bottom centre (the lamp sits under the needle pivot).
        fill(&layer, inner, s->face_c, s->face_e, ir, 2, lv_pct(50), lv_pct(s->shape == FACE_DOME ? 50 : 60));
        // Depth: the bezel casts a shadow onto the top of the face, and its top edge catches the light.
        band(&layer, (lv_area_t){inner.x1, inner.y1, inner.x2, inner.y1 + ih / 5}, 0x000000, LV_OPA_40,
             LV_OPA_TRANSP, ir);
        {
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.radius = radius;
            d.bg_opa = LV_OPA_TRANSP;
            d.border_width = 2;
            d.border_side = LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_LEFT;
            d.border_color = lv_color_white();
            d.border_opa = LV_OPA_40;
            lv_draw_rect(&layer, &d, &face);
        }
        if (s->shape == FACE_DOME) {
            int base_y = (face.y1 + face.y2) / 2;
            // glass highlight across the top of the dome
            lv_area_t hl = {inner.x1 + fw / 5, inner.y1 + 8, inner.x2 - fw / 5, inner.y1 + fh / 9};
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.radius = LV_RADIUS_CIRCLE;
            d.bg_color = lv_color_white();
            d.bg_opa = LV_OPA_30;
            lv_draw_rect(&layer, &d, &hl);
            // cut away the lower half, then a dark base with a thin blue edge light
            fill(&layer, (lv_area_t){0, base_y, w - 1, h - 1}, s->bg, s->bg, 0, 1, 0, 0);
            fill(&layer, (lv_area_t){face.x1 - 6, base_y, face.x2 + 6, base_y + 18}, 0x10202E, 0x05080C, 4, 1, 0, 0);
            fill(&layer, (lv_area_t){face.x1 + 10, base_y, face.x2 - 10, base_y + 2}, 0x5AB8FF, 0x5AB8FF, 1, 1, 0, 0);
        }
    }

    // Scale: shadow pass first (offset, translucent), then the printed scale.
    if (s->bar) {
        float y = m->bar_y, x0 = ray_x(m, 0, y), x1 = ray_x(m, 1.0f, y), x2 = ray_x(m, 1.412538f, y);
        int bh = s->arc_w;
        // shadow of the bar
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = lv_color_black();
        d.bg_opa = LV_OPA_30;
        d.radius = 2;
        lv_area_t sh = {(int)x0 + SHADOW_DX, (int)y + SHADOW_DY, (int)x2 + SHADOW_DX, (int)y + bh + SHADOW_DY};
        lv_draw_rect(&layer, &d, &sh);
        fill(&layer, (lv_area_t){(int)x0, (int)y, (int)x1, (int)y + bh}, s->scale, 0x3A3A3A, 2, 1, 0, 0);
        fill(&layer, (lv_area_t){(int)x1 + 3, (int)y, (int)x2, (int)y + bh}, s->over, s->over, 2, 1, 0, 0);
        if (s->over == 0xFFFFFF)
            outline_rect(&layer, (lv_area_t){(int)x1 + 3, (int)y, (int)x2, (int)y + bh}, 0x8A8A8A);
        static const int bv[] = {-20, -15, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3};
        static const char *bl[] = {"-20", NULL, "-10", "-7", "-5", NULL, "-2", NULL, "0", "+1", NULL, "+3"};
        for (unsigned i = 0; i < sizeof(bv) / sizeof(bv[0]); i++) {
            float amp = powf(10, bv[i] / 20.0f);
            bool over = bv[i] > 0;
            float len = bl[i] ? 30 : 18;
            // ticks lean along the needle ray, like a real movement seen from the front
            float ty = y - len;
            lv_point_precise_t a = {ray_x(m, amp, y), y}, b = {ray_x(m, amp, ty), ty};
            line_opa(&layer, (lv_point_precise_t){a.x + SHADOW_DX, a.y + SHADOW_DY},
                     (lv_point_precise_t){b.x + SHADOW_DX, b.y + SHADOW_DY}, 3, 0x000000, LV_OPA_20);
            line(&layer, a, b, over ? 4 : 3, over ? s->over : s->scale);
            if (bl[i])
                text(&layer, (int)ray_x(m, amp, y - 52), (int)(y - 52), bl[i], s->scale, 14);
        }
    } else {
        float a_lo = angle_of(m, 0), a_hi = angle_of(m, 1.412538f), a_zero = angle_of(m, 1.0f);
        arc_ex(&layer, m, m->r, s->arc_w + 1, a_lo, a_hi, 0x000000, SHADOW_DX / 2, SHADOW_DY / 2, LV_OPA_30);
        if (s->over_band)
            arc_ex(&layer, m, m->r - s->arc_w - 2, 7, a_zero, a_hi, 0x000000, SHADOW_DX / 2, SHADOW_DY / 2, LV_OPA_30);
        arc(&layer, m, m->r, s->arc_w, a_lo, a_hi, s->scale);
        if (s->over_band)
            arc(&layer, m, m->r - s->arc_w - 2, 7, a_zero, a_hi, s->over);
        static const int values[] = {-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3};
        static const char *labels[] = {"-20", "-10", "-7", "-5", "-3", "-2", "-1", "0", "+1", "+2", "+3"};
        int font = m->r > 260 ? 24 : 14;
        for (unsigned i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
            float amp = powf(10, values[i] / 20.0f);
            bool over = values[i] > 0;
            bool major = values[i] == -20 || values[i] == -10 || values[i] == -5 || values[i] == 0 || values[i] == 3;
            uint32_t c = over ? s->over : s->scale;
            if (s->end_dots) {
                // minimal style: orange ticks only, longer at the ends
                line(&layer, at(m, amp, m->r - 4), at(m, amp, m->r + (major ? 14 : 8)), major ? 3 : 2,
                     over || i == 0 ? s->over : s->scale);
                continue;
            }
            line(&layer, at(m, amp, m->r), at(m, amp, m->r + (major ? 16 : 10)), major ? 3 : 2, c);
            bool show = s->labels == LBL_FULL || (s->labels == LBL_SPARSE && (major || values[i] == -7 || values[i] == -3));
            if (show) {
                lv_point_precise_t p = at(m, amp, m->r + (font == 24 ? 40 : 30));
                text(&layer, (int)p.x, (int)p.y, labels[i], c, font);
            }
        }
        if (s->end_dots) {
            // a fine minor-tick ring between -20 and 0
            for (int k = 0; k <= 40; k++) {
                float amp = k / 40.0f;
                line(&layer, at(m, amp, m->r - 2), at(m, amp, m->r + 4), 1, s->scale);
            }
        } else {
            // 0-100 % sub-scale under the arc
            for (int p = 0; p <= 100; p += 10) {
                float amp = p / 100.0f;
                line(&layer, at(m, amp, m->r - 14), at(m, amp, m->r - (p % 50 ? 18 : 22)), 1, s->scale);
            }
        }

    }

    // Captions
    int cap_size = m->r > 260 ? 48 : 32;
    if (s->top_center) text(&layer, (int)m->px, inner.y1 + ih / 2 - 10, s->top_center, s->scale, cap_size);
    if (s->shape == FACE_DOME) {
        lv_point_precise_t lo = at(m, 0, m->r + 26), hi = at(m, 1.412538f, m->r + 26);
        text(&layer, (int)lo.x, (int)lo.y, "-", s->scale, 32);
        text(&layer, (int)hi.x, (int)hi.y, "+", s->over, 32);
        text(&layer, (int)m->px, (int)(m->py - 34), s->center, 0xFFFFFF, 32);
    } else if (s->bar) {
        text(&layer, (int)m->px, (int)(m->bar_y + s->arc_w + 44), s->center, 0xFFFFFF, 24);
    } else if (s->center && s->cap != CAP_DOME) {
        text(&layer, (int)m->px, (int)(m->py - m->r * 0.42f), s->center, s->scale, cap_size);
    }
    if (s->top_left) text(&layer, inner.x1 + 40, inner.y1 + 22, s->top_left, s->scale, 24);
    if (s->top_right) text(&layer, inner.x2 - 40, inner.y1 + 22, s->top_right, s->scale, 24);
    if (!s->strip && s->cap != CAP_DOME && !s->bar && s->shape != FACE_DOME && channel && *channel) {
        int cy = s->shape == FACE_NONE ? h - 30 : (int)fminf(m->py + 30, inner.y2 - 20);
        text(&layer, (int)m->px, cy, channel[0] == 'L' ? "LEFT" : channel[0] == 'R' ? "RIGHT" : channel,
             s->scale, 14);
    }
    lv_canvas_finish_layer(canvas, &layer);

    // Needle shadow first, so the needle itself sits above it.
    m->shadow = lv_line_create(m->root);
    lv_obj_set_style_line_width(m->shadow, s->needle_w + 1, 0);
    lv_obj_set_style_line_color(m->shadow, lv_color_black(), 0);
    lv_obj_set_style_line_opa(m->shadow, s->bg > 0x808080 ? LV_OPA_30 : LV_OPA_50, 0);
    lv_obj_set_style_line_rounded(m->shadow, true, 0);
    m->needle = lv_line_create(m->root);
    lv_obj_set_style_line_width(m->needle, s->needle_w, 0);
    lv_obj_set_style_line_color(m->needle, lv_color_hex(s->needle), 0);
    lv_obj_set_style_line_rounded(m->needle, true, 0);

    // Objects drawn over the needle base
    if (s->strip) {
        lv_obj_t *strip = lv_obj_create(m->root);
        lv_obj_remove_style_all(strip);
        lv_obj_set_pos(strip, inner.x1, inner.y2 - strip_h + 1);
        lv_obj_set_size(strip, lv_area_get_width(&inner), strip_h);
        lv_obj_set_style_bg_opa(strip, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(strip, lv_color_hex(s->strip_color), 0);
        lv_obj_set_style_border_side(strip, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_width(strip, 2, 0);
        lv_obj_set_style_border_color(strip, lv_color_hex(s->scale), 0);
        lv_obj_t *l = lv_label_create(strip);
        lv_label_set_text(l, channel && channel[0] == 'R' ? "RIGHT" : "LEFT");
        lv_obj_set_style_text_font(l, ui_font(14), 0);
        lv_obj_set_style_text_color(l, lv_color_hex(s->scale), 0);
        lv_obj_center(l);
        // frame strip below the face hides the needle root
        lv_obj_t *frame = lv_obj_create(m->root);
        lv_obj_remove_style_all(frame);
        lv_obj_set_pos(frame, face.x1, inner.y2 + 1);
        lv_obj_set_size(frame, fw, face.y2 - inner.y2 + (h - face.y2));
        lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(frame, lv_color_hex(s->bezel_out), 0);
    }
    if (s->cap == CAP_DOME) {
        int d = (int)(m->r * 0.42f);
        lv_obj_t *cap = lv_obj_create(m->root);
        lv_obj_remove_style_all(cap);
        lv_obj_set_size(cap, d * 2, d * 2);
        lv_obj_set_pos(cap, (int)m->px - d, (int)m->py - d);
        lv_obj_set_style_radius(cap, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(cap, LV_OPA_COVER, 0);
        bool light = s->bg > 0x808080;
        lv_obj_set_style_bg_color(cap, lv_color_hex(light ? 0x2A2A2A : 0x4A3420), 0);
        lv_obj_set_style_bg_grad_color(cap, lv_color_hex(light ? 0x0A0A0A : 0x1A120A), 0);
        lv_obj_set_style_bg_grad_dir(cap, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_width(cap, 3, 0);
        lv_obj_set_style_border_color(cap, lv_color_hex(light ? 0x5A5A5A : 0xA07A48), 0);
        lv_obj_t *l = lv_label_create(cap);
        lv_label_set_text_fmt(l, "dB\n%s", channel && channel[0] == 'R' ? "RIGHT" : "LEFT");
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(l, ui_font(d > 90 ? 32 : 24), 0);
        lv_obj_set_style_text_line_space(l, -4, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(0xE8DCC8), 0);
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, d / 5);
        lv_obj_clear_flag(cap, LV_OBJ_FLAG_CLICKABLE);
    } else if (s->cap == CAP_BLACK) {
        // Black half-disc over the pivot (the lower half is clipped by the meter edge), silver hub.
        int d = (int)(h * 0.11f);
        lv_obj_t *cap = lv_obj_create(m->root);
        lv_obj_remove_style_all(cap);
        lv_obj_clear_flag(cap, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(cap, d * 2, d * 2);
        lv_obj_set_pos(cap, (int)m->px - d, (int)m->py - d);
        lv_obj_set_style_radius(cap, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(cap, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(cap, lv_color_hex(0x3A3A3A), 0);
        lv_obj_set_style_bg_grad_color(cap, lv_color_hex(0x050505), 0);
        lv_obj_set_style_bg_grad_dir(cap, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_width(cap, 2, 0);
        lv_obj_set_style_border_color(cap, lv_color_hex(0x6A6A6A), 0);
        lv_obj_set_style_border_side(cap, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_shadow_width(cap, 18, 0);
        lv_obj_set_style_shadow_opa(cap, LV_OPA_40, 0);
        lv_obj_set_style_shadow_offset_y(cap, -2, 0);
        int hub = d * 3 / 10;
        lv_obj_t *silver = lv_obj_create(cap);
        lv_obj_remove_style_all(silver);
        lv_obj_clear_flag(silver, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(silver, hub * 2, hub * 2);
        lv_obj_align(silver, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_radius(silver, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(silver, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(silver, lv_color_hex(0xF4F6F8), 0);
        lv_obj_set_style_bg_grad_color(silver, lv_color_hex(0x7A8088), 0);
        lv_obj_set_style_bg_grad_dir(silver, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_width(silver, 1, 0);
        lv_obj_set_style_border_color(silver, lv_color_hex(0x30343A), 0);
    } else if (s->cap == CAP_SILVER) {
        int d = 13;
        lv_obj_t *cap = lv_obj_create(m->root);
        lv_obj_remove_style_all(cap);
        lv_obj_set_size(cap, d * 2, d * 2);
        lv_obj_set_pos(cap, (int)m->px - d, (int)m->py - d);
        lv_obj_set_style_radius(cap, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(cap, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(cap, lv_color_hex(0xE0E4E8), 0);
        lv_obj_set_style_bg_grad_color(cap, lv_color_hex(0x6A7078), 0);
        lv_obj_set_style_bg_grad_dir(cap, LV_GRAD_DIR_VER, 0);
        lv_obj_clear_flag(cap, LV_OBJ_FLAG_CLICKABLE);
    }

    // Peak LED in the corner of the face
    m->peak = lv_obj_create(m->root);
    lv_obj_remove_style_all(m->peak);
    lv_obj_set_size(m->peak, 12, 12);
    if (s->shape == FACE_DOME)
        lv_obj_set_pos(m->peak, (int)(m->px + m->r * 0.55f), (int)m->py - 30);
    else
        lv_obj_set_pos(m->peak, s->shape == FACE_NONE ? w - 30 : inner.x2 - 26, s->shape == FACE_NONE ? 18 : inner.y1 + 14);
    lv_obj_set_style_radius(m->peak, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(m->peak, LV_OPA_COVER, 0);
    analog_meter_update(m, 0, false);
    return m;
}

void analog_meter_update(analog_meter_t *m, float amplitude, bool peak)
{
    if (!m) return;
    if (!isfinite(amplitude)) amplitude = 0;
    // A real movement pegs slightly past full scale; allow ~2 degrees of travel.
    amplitude = fmaxf(-0.02f, fminf(amplitude, 1.44f));
    float tail = m->s->cap == CAP_DOME ? m->r * 0.30f : 0;
    m->points[0] = tail > 0 ? at(m, amplitude, tail) : (lv_point_precise_t){m->px, m->py};
    if (m->s->bar) {
        // long needle: tip passes the scale bar by ~60 px
        float a = angle_of(m, amplitude);
        float len = (m->py - (m->bar_y - 62)) / -sinf(a);
        m->points[1] = at(m, amplitude, len);
    } else {
        m->points[1] = at(m, amplitude, m->r - 6);
    }
    lv_line_set_points(m->needle, m->points, 2);
    for (int i = 0; i < 2; i++)
        m->shadow_points[i] = (lv_point_precise_t){m->points[i].x + SHADOW_DX, m->points[i].y + SHADOW_DY};
    lv_line_set_points(m->shadow, m->shadow_points, 2);
    lv_obj_set_style_bg_color(m->peak, lv_color_hex(peak ? 0xFF3322 : 0x3A2A26), 0);
}

lv_obj_t *analog_meter_object(analog_meter_t *m)
{
    return m ? m->root : NULL;
}
