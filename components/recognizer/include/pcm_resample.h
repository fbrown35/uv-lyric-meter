#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
// Rational windowed-sinc resampler for mono s16 PCM (e.g. 48 kHz -> 44.1 kHz
// for Shazam). Output is headerless signed 16-bit little-endian bytes.
// Returns the number of output samples for `input_samples`, 0 if unsupported.
size_t pcm_resample_count(size_t input_samples, uint32_t input_rate,
                          uint32_t output_rate);
// `capacity` is in bytes and must hold pcm_resample_count(...) * 2 bytes.
// The optional callback runs every 512 output samples so a long conversion
// never starves the idle task (task watchdog).
bool pcm_resample_s16le(uint8_t *output, size_t capacity, const int16_t *input,
                        size_t samples, uint32_t input_rate,
                        uint32_t output_rate, void (*yield_callback)(void));
