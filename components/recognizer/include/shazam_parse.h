#pragma once
#include <stddef.h>
// Defensive extractor for the RapidAPI (apidojo) Shazam songs/v2/detect JSON.
// Never crashes on malformed or unexpected input; strings are UTF-8 safe
// truncated and always NUL terminated.
typedef struct {
  char title[192], artist[192], album[192], release[32];
  char cover[768], cover_hq[768];
  // Position in the song (ms) at the start of the uploaded sample.
  int offset_ms;
} shazam_track_t;
typedef enum {
  SHAZAM_PARSE_MATCH,
  SHAZAM_PARSE_NO_MATCH, // valid JSON, empty matches or no track title
  SHAZAM_PARSE_ERROR     // not JSON / not an object
} shazam_parse_result_t;
shazam_parse_result_t shazam_parse(const char *json, size_t length,
                                   shazam_track_t *out);
