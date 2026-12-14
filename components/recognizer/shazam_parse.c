#include "shazam_parse.h"
#include "cJSON.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

static void copy(char *out, size_t cap, const char *in) {
  if (!in)
    in = "";
  size_t n = strlen(in);
  if (n >= cap) {
    n = cap - 1;
    while (n && ((unsigned char)in[n] & 0xc0) == 0x80)
      n--;
  }
  memcpy(out, in, n);
  out[n] = 0;
}
static const char *text(const cJSON *j, const char *key) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
  return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}
static bool https(const char *url) { return strncmp(url, "https://", 8) == 0; }
// Metadata titles follow the request locale, so accept English and Korean.
static bool is_album(const char *t) {
  return !strcmp(t, "Album") || !strcmp(t, "앨범");
}
static bool is_release(const char *t) {
  return !strcmp(t, "Released") || !strcmp(t, "Release date") ||
         !strcmp(t, "발매") || !strcmp(t, "발매일") || !strcmp(t, "출시");
}
shazam_parse_result_t shazam_parse(const char *body, size_t length,
                                   shazam_track_t *out) {
  if (!out)
    return SHAZAM_PARSE_ERROR;
  memset(out, 0, sizeof(*out));
  if (!body || !length)
    return SHAZAM_PARSE_ERROR;
  cJSON *json = cJSON_ParseWithLength(body, length);
  if (!cJSON_IsObject(json)) {
    cJSON_Delete(json);
    return SHAZAM_PARSE_ERROR;
  }
  const cJSON *matches = cJSON_GetObjectItemCaseSensitive(json, "matches");
  const cJSON *track = cJSON_GetObjectItemCaseSensitive(json, "track");
  if (!cJSON_IsArray(matches) || cJSON_GetArraySize(matches) < 1 ||
      !cJSON_IsObject(track) || !*text(track, "title")) {
    cJSON_Delete(json);
    return SHAZAM_PARSE_NO_MATCH;
  }
  copy(out->title, sizeof(out->title), text(track, "title"));
  copy(out->artist, sizeof(out->artist), text(track, "subtitle"));
  const cJSON *offset =
      cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(matches, 0), "offset");
  if (cJSON_IsNumber(offset) && isfinite(offset->valuedouble) &&
      offset->valuedouble > 0 && offset->valuedouble < 86400)
    out->offset_ms = (int)lround(offset->valuedouble * 1000);
  const cJSON *images = cJSON_GetObjectItemCaseSensitive(track, "images");
  if (https(text(images, "coverart")))
    copy(out->cover, sizeof(out->cover), text(images, "coverart"));
  if (https(text(images, "coverarthq")))
    copy(out->cover_hq, sizeof(out->cover_hq), text(images, "coverarthq"));
  const cJSON *section;
  cJSON_ArrayForEach(section, cJSON_GetObjectItemCaseSensitive(track, "sections")) {
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(section, "metadata")) {
      const char *title = text(item, "title");
      if (!out->album[0] && is_album(title))
        copy(out->album, sizeof(out->album), text(item, "text"));
      else if (!out->release[0] && is_release(title))
        copy(out->release, sizeof(out->release), text(item, "text"));
    }
  }
  cJSON_Delete(json);
  return SHAZAM_PARSE_MATCH;
}
