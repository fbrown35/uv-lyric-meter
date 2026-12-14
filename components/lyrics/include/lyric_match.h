// Decides whether an LRCLIB search result is the recognized song even when the
// two services spell it differently (English vs Hangul, "태연 (TAEYEON)" vs
// "TAEYEON", case, punctuation). Pure C, used by music_service.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// Lowercase ASCII letters/digits and keep every non-ASCII (e.g. Hangul) byte;
// drop spaces and punctuation. Output is always NUL-terminated.
void lyric_normalize(char *out, size_t cap, const char *in);
// True if one normalized name contains the other (both at least 2 bytes).
bool lyric_name_match(const char *a, const char *b);

typedef struct {
  const char *titles[3], *artists[3]; // recognized spellings, NULL/"" unused
  double duration_s;                  // <= 0 when unknown
} lyric_want_t;

// Returns a score (lower is better) or a negative value when the candidate is
// rejected. `artist_only` enables the weakest rule (same artist + duration
// within 1 s), used only for searches by artist name.
double lyric_candidate_score(const lyric_want_t *want, const char *title,
                             const char *artist, double duration_s,
                             bool synced, bool artist_only);
