// 20-band log-spaced spectrum analyzer and falling peak caps. Pure C, host-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SPECTRUM_FFT_N 2048
#define SPECTRUM_BANDS 20
#define SPECTRUM_FLOOR_DB (-90.0f)

// Band centres in Hz (labels shown under the bars).
extern const float spectrum_band_hz[SPECTRUM_BANDS];
extern const char *const spectrum_band_label[SPECTRUM_BANDS];

typedef struct {
    uint32_t rate;
    size_t filled, pos;          // history ring of the newest SPECTRUM_FFT_N samples
    float history[SPECTRUM_FFT_N];
    float window[SPECTRUM_FFT_N];
    float re[SPECTRUM_FFT_N], im[SPECTRUM_FFT_N];
    float window_power;          // sum of window^2
    uint16_t lo[SPECTRUM_BANDS], hi[SPECTRUM_BANDS]; // inclusive bin ranges
} spectrum_t;

// Caller provides storage (about 40 KB; PSRAM is fine).
void spectrum_init(spectrum_t *s, uint32_t sample_rate);
void spectrum_push(spectrum_t *s, const int16_t *samples, size_t n);
// Writes per-band level in dB re a full-scale sine (a full-scale sine at a band
// centre reads ~0 dB). Returns 0 until a full window has been collected.
int spectrum_compute(spectrum_t *s, float out_db[SPECTRUM_BANDS]);

// Bar/peak ballistics shared by the LED meters: fast attack, linear release,
// and a peak cap that holds, then falls with gravity (accelerating).
typedef struct {
    float level, peak, peak_velocity, hold;
} peak_fall_t;

typedef struct {
    float floor_db, attack_s, release_db_s, hold_s, gravity_db_s2;
} peak_fall_cfg_t;

void peak_fall_init(peak_fall_t *p, float floor_db);
void peak_fall_step(peak_fall_t *p, const peak_fall_cfg_t *cfg, float target_db, float dt);

#ifdef __cplusplus
}
#endif
