#include "silence_timer.h"

void silence_timer_init(silence_timer_t *t, float tau_us, float music_fraction) {
  *t = (silence_timer_t){.tau_us = tau_us, .music_fraction = music_fraction};
}
int64_t silence_timer_step(silence_timer_t *t, int64_t now_us, bool loud) {
  if (t->last_us) {
    float dt = (float)(now_us - t->last_us);
    float a = dt >= t->tau_us ? 1.0f : dt / t->tau_us; // first-order EMA
    t->loud_avg += a * ((loud ? 1.0f : 0.0f) - t->loud_avg);
  }
  t->last_us = now_us;
  if (t->loud_avg >= t->music_fraction || !t->quiet_since) {
    t->quiet_since = now_us;
    return 0;
  }
  return now_us - t->quiet_since;
}
