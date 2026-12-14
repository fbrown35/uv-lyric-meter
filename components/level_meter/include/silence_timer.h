// Tracks how long the input has been without *sustained* sound. A moving
// average of "loud" samples (time constant tau) must exceed `music_fraction`
// for sound to count as music; scattered noises and short events do not
// restart the timer.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  int64_t quiet_since, last_us;
  float loud_avg, tau_us, music_fraction;
} silence_timer_t;

void silence_timer_init(silence_timer_t *t, float tau_us, float music_fraction);
// Feed one level sample; returns microseconds of silence so far (0 = music).
int64_t silence_timer_step(silence_timer_t *t, int64_t now_us, bool loud);
