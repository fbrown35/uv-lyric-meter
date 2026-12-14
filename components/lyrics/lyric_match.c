#include "lyric_match.h"
#include <math.h>
#include <string.h>

void lyric_normalize(char *out, size_t cap, const char *in) {
  size_t n = 0;
  for (; in && *in && n + 1 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if (c >= 'A' && c <= 'Z')
      out[n++] = (char)(c - 'A' + 'a');
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80)
      out[n++] = (char)c;
  }
  // Never end on a partial UTF-8 sequence.
  size_t lead = n;
  while (lead && ((unsigned char)out[lead - 1] & 0xC0) == 0x80)
    lead--;
  if (lead) {
    unsigned char b = (unsigned char)out[lead - 1];
    size_t len = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
    if (lead - 1 + len > n)
      n = lead - 1;
  }
  if (cap)
    out[n] = 0;
}
bool lyric_name_match(const char *a, const char *b) {
  char na[192], nb[192];
  lyric_normalize(na, sizeof(na), a);
  lyric_normalize(nb, sizeof(nb), b);
  if (strlen(na) < 2 || strlen(nb) < 2)
    return false;
  return strstr(na, nb) || strstr(nb, na);
}
static bool any_match(const char *const names[3], const char *candidate) {
  for (int i = 0; i < 3; i++)
    if (names[i] && *names[i] && lyric_name_match(names[i], candidate))
      return true;
  return false;
}
double lyric_candidate_score(const lyric_want_t *want, const char *title,
                             const char *artist, double duration_s,
                             bool synced, bool artist_only) {
  bool title_ok = any_match(want->titles, title);
  bool artist_ok = any_match(want->artists, artist);
  bool known = want->duration_s > 0 && duration_s > 0;
  double delta = known ? fabs(want->duration_s - duration_s) : 0;
  double limit;
  if (title_ok && artist_ok)
    limit = known ? 3.0 : 1e9; // same as before, but spelling-tolerant
  else if (title_ok && known)
    limit = 2.0; // artist written in another script
  else if (artist_ok && known && artist_only)
    limit = 1.0; // title written in another script
  else
    return -1;
  if (delta > limit)
    return -1;
  // Prefer synced lyrics, then stronger name evidence, then closer duration.
  return delta + (synced ? 0 : 10) + (title_ok && artist_ok ? 0 : 5);
}
