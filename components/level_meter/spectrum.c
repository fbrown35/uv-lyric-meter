#include "spectrum.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

const float spectrum_band_hz[SPECTRUM_BANDS] = {
    50, 69, 94, 129, 176, 241, 331, 453, 620, 850,
    1200, 1600, 2200, 3000, 4100, 5600, 7700, 11000, 14000, 20000};
const char *const spectrum_band_label[SPECTRUM_BANDS] = {
    "50", "69", "94", "129", "176", "241", "331", "453", "620", "850",
    "1.2k", "1.6k", "2.2k", "3.0k", "4.1k", "5.6k", "7.7k", "11k", "14k", "20k"};

void spectrum_init(spectrum_t *s, uint32_t rate)
{
    memset(s, 0, sizeof(*s));
    s->rate = rate ? rate : 48000;
    for (int i = 0; i < SPECTRUM_FFT_N; i++) {
        s->window[i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * i / (SPECTRUM_FFT_N - 1));
        s->window_power += s->window[i] * s->window[i];
    }
    const float bin_hz = (float)s->rate / SPECTRUM_FFT_N;
    const int max_bin = SPECTRUM_FFT_N / 2 - 1;
    for (int b = 0; b < SPECTRUM_BANDS; b++) {
        float c = spectrum_band_hz[b];
        float lo = b ? sqrtf(c * spectrum_band_hz[b - 1]) : c / sqrtf(spectrum_band_hz[1] / c);
        float hi = b + 1 < SPECTRUM_BANDS ? sqrtf(c * spectrum_band_hz[b + 1])
                                          : c * sqrtf(c / spectrum_band_hz[b - 1]);
        int l = (int)ceilf(lo / bin_hz), h = (int)floorf(hi / bin_hz);
        // Nothing audible lives above 20 kHz; the codec/board noise there
        // (seen as a lit 20k bar in a silent room) is left out.
        int audible = (int)floorf(20000.0f / bin_hz);
        if (h > audible) h = audible;
        if (h > max_bin) h = max_bin;
        if (l < 1) l = 1;
        if (h < l) l = h = (int)lroundf(c / bin_hz); // narrow low bands: nearest bin
        if (l > max_bin) l = h = max_bin;
        s->lo[b] = (uint16_t)l;
        s->hi[b] = (uint16_t)h;
    }
}

void spectrum_push(spectrum_t *s, const int16_t *samples, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        s->history[s->pos] = samples[i] * (1.0f / 32768.0f);
        s->pos = (s->pos + 1) % SPECTRUM_FFT_N;
    }
    s->filled = s->filled + n > SPECTRUM_FFT_N ? SPECTRUM_FFT_N : s->filled + n;
}

static void fft(float *re, float *im, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        float ang = -2.0f * (float)M_PI / len;
        float wr = cosf(ang), wi = sinf(ang);
        for (int i = 0; i < n; i += len) {
            float cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                int a = i + k, b = a + len / 2;
                float tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
                float nr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = nr;
            }
        }
    }
}

int spectrum_compute(spectrum_t *s, float out[SPECTRUM_BANDS])
{
    if (s->filled < SPECTRUM_FFT_N) return 0;
    float mean = 0;
    for (int i = 0; i < SPECTRUM_FFT_N; i++) mean += s->history[i];
    mean /= SPECTRUM_FFT_N;
    for (int i = 0; i < SPECTRUM_FFT_N; i++) {
        s->re[i] = (s->history[(s->pos + i) % SPECTRUM_FFT_N] - mean) * s->window[i];
        s->im[i] = 0;
    }
    fft(s->re, s->im, SPECTRUM_FFT_N);
    // One-sided band energy S -> mean square 2S/(N*sum w^2); report 10log10(2*ms)
    // so a full-scale sine reads 0 dB, matching the AES17 level meter.
    const float scale = 4.0f / (SPECTRUM_FFT_N * s->window_power);
    for (int b = 0; b < SPECTRUM_BANDS; b++) {
        float e = 0;
        for (int k = s->lo[b]; k <= s->hi[b]; k++) e += s->re[k] * s->re[k] + s->im[k] * s->im[k];
        float v = e * scale;
        float db = v > 1e-12f ? 10.0f * log10f(v) : SPECTRUM_FLOOR_DB;
        out[b] = db < SPECTRUM_FLOOR_DB ? SPECTRUM_FLOOR_DB : db;
    }
    return 1;
}

void peak_fall_init(peak_fall_t *p, float floor_db)
{
    *p = (peak_fall_t){floor_db, floor_db, 0, 0};
}

void peak_fall_step(peak_fall_t *p, const peak_fall_cfg_t *c, float target, float dt)
{
    if (!p || !c || !isfinite(target) || !isfinite(dt) || dt <= 0) return;
    if (dt > 0.25f) dt = 0.25f; // a stalled frame must not teleport the caps
    if (target < c->floor_db) target = c->floor_db;
    if (target > p->level)
        p->level = target + (p->level - target) * expf(-dt / c->attack_s);
    else
        p->level = fmaxf(target, p->level - c->release_db_s * dt);
    if (p->level >= p->peak) {
        p->peak = p->level;
        p->peak_velocity = 0;
        p->hold = c->hold_s;
        return;
    }
    float fall_dt = dt;
    if (p->hold > 0) {
        fall_dt = dt > p->hold ? dt - p->hold : 0;
        p->hold = p->hold > dt ? p->hold - dt : 0;
    }
    if (fall_dt > 0) {
        p->peak -= (p->peak_velocity + 0.5f * c->gravity_db_s2 * fall_dt) * fall_dt;
        p->peak_velocity += c->gravity_db_s2 * fall_dt;
    }
    if (p->peak <= p->level) {
        p->peak = p->level;
        p->peak_velocity = 0;
    }
}
