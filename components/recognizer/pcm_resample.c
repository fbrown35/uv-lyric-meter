#include "pcm_resample.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define HALF_TAPS 16
#define TAPS (2 * HALF_TAPS)
#define MAX_PHASES 1024

static uint32_t gcd(uint32_t a, uint32_t b) {
  while (b) {
    uint32_t t = a % b;
    a = b;
    b = t;
  }
  return a;
}
static bool ratio(uint32_t in, uint32_t out, uint32_t *up, uint32_t *down) {
  if (in < 8000 || in > 192000 || out < 8000 || out > 192000)
    return false;
  uint32_t g = gcd(in, out);
  *up = out / g;
  *down = in / g;
  return *up <= MAX_PHASES;
}
size_t pcm_resample_count(size_t n, uint32_t in, uint32_t out) {
  uint32_t up, down;
  if (!n || !ratio(in, out, &up, &down) || n > SIZE_MAX / up)
    return 0;
  return (size_t)((uint64_t)n * up / down);
}
static void put(uint8_t *p, int16_t v) {
  p[0] = (uint8_t)((uint16_t)v & 0xff);
  p[1] = (uint8_t)((uint16_t)v >> 8);
}
bool pcm_resample_s16le(uint8_t *out, size_t cap, const int16_t *in, size_t n,
                        uint32_t in_rate, uint32_t out_rate,
                        void (*yield_callback)(void)) {
  uint32_t up, down;
  size_t count = pcm_resample_count(n, in_rate, out_rate);
  if (!out || !in || !count || cap / 2 < count ||
      !ratio(in_rate, out_rate, &up, &down))
    return false;
  if (up == down) {
    for (size_t i = 0; i < count; i++)
      put(out + i * 2, in[i]);
    return true;
  }
  // Low-pass at 90% of the lower Nyquist, normalized to the input rate.
  const double pi = 3.141592653589793;
  double cutoff = 0.45 * (out_rate < in_rate ? out_rate : in_rate) / in_rate;
  // One normalized coefficient row per fractional phase (polyphase table).
  float *table = malloc(sizeof(float) * TAPS * up);
  if (!table)
    return false;
  for (uint32_t phase = 0; phase < up; phase++) {
    double frac = (double)phase / up, sum = 0;
    float *row = table + (size_t)phase * TAPS;
    for (int k = 0; k < TAPS; k++) {
      double x = (k - (HALF_TAPS - 1)) - frac;
      double sinc = fabs(x) < 1e-10 ? 2 * cutoff
                                    : sin(2 * pi * cutoff * x) / (pi * x);
      double w = sinc * (0.5 + 0.5 * cos(pi * x / (HALF_TAPS + 1)));
      row[k] = (float)w;
      sum += w;
    }
    for (int k = 0; k < TAPS; k++)
      row[k] = (float)(row[k] / sum);
  }
  for (size_t i = 0; i < count; i++) {
    if (yield_callback && i % 512 == 0)
      yield_callback();
    uint64_t position = (uint64_t)i * down;
    size_t base = (size_t)(position / up);
    const float *row = table + (size_t)(position % up) * TAPS;
    float sum = 0;
    for (int k = 0; k < TAPS; k++) {
      long index = (long)base + k - (HALF_TAPS - 1);
      if (index < 0)
        index = 0;
      else if ((size_t)index >= n)
        index = (long)n - 1;
      sum += in[index] * row[k];
    }
    sum = fmaxf(-32768.0f, fminf(32767.0f, sum));
    put(out + i * 2, (int16_t)lroundf(sum));
  }
  free(table);
  return true;
}
