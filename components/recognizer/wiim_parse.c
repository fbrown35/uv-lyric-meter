#include "wiim_parse.h"

#include "cJSON.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Copies at most cap-1 bytes without splitting a UTF-8 sequence.
static void copy_utf8(char *out, size_t cap, const char *in)
{
    if (!cap) return;
    size_t n = strlen(in);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)in[n] & 0xC0) == 0x80) n--;
    }
    memcpy(out, in, n);
    out[n] = 0;
}

static bool placeholder(const char *s)
{
    static const char *const values[] = {"unknow", "unknown", "un_known", "null", "none", ""};
    while (*s == ' ') s++;
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++)
        if (strcasecmp(s, values[i]) == 0) return true;
    return false;
}

static void field(char *out, size_t cap, const char *value)
{
    out[0] = 0;
    if (value && !placeholder(value)) copy_utf8(out, cap, value);
}

// LinkPlay documentation shows some keys with a trailing space ("albumArtURI ").
static const cJSON *item(const cJSON *obj, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (v) return v;
    char spaced[48];
    size_t n = strlen(key);
    if (n + 2 > sizeof(spaced)) return NULL;
    memcpy(spaced, key, n);
    spaced[n] = ' ';
    spaced[n + 1] = 0;
    return cJSON_GetObjectItemCaseSensitive(obj, spaced);
}

static const char *str(const cJSON *obj, const char *key)
{
    const cJSON *v = item(obj, key);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static int num(const cJSON *obj, const char *key)
{
    const cJSON *v = item(obj, key);
    if (cJSON_IsNumber(v)) return v->valueint;
    if (cJSON_IsString(v)) {
        char *end;
        long x = strtol(v->valuestring, &end, 10);
        if (end != v->valuestring && x >= 0 && x <= 0x7FFFFFFF) return (int)x;
    }
    return 0;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool wiim_hex_decode(const char *hex, char *out, size_t cap)
{
    if (!cap) return false;
    out[0] = 0;
    size_t n = strlen(hex);
    if (n % 2) return false;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 2) {
        int hi = hexval((unsigned char)hex[i]), lo = hexval((unsigned char)hex[i + 1]);
        if (hi < 0 || lo < 0) { out[0] = 0; return false; }
        if (o + 1 >= cap) break;
        out[o++] = (char)(hi * 16 + lo);
    }
    out[o] = 0;
    // a truncated buffer must not end inside a UTF-8 sequence
    while (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0x80) o--;
    if (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0xC0) {
        size_t start = o - 1;
        unsigned char lead = (unsigned char)out[start];
        size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
        size_t have = strlen(out + start);
        if (have < need) out[start] = 0;
    }
    return true;
}

// Title fields are hex on most firmware; accept plain text too.
static void text_or_hex(char *out, size_t cap, const char *value)
{
    out[0] = 0;
    if (!value) return;
    bool hex = *value && strlen(value) % 2 == 0;
    for (const char *p = value; *p && hex; p++) hex = isxdigit((unsigned char)*p);
    char decoded[384];
    if (hex && wiim_hex_decode(value, decoded, sizeof(decoded))) field(out, cap, decoded);
    else field(out, cap, value);
}

bool wiim_parse_status(const char *json, size_t length, wiim_status_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *j = cJSON_ParseWithLength(json, length);
    if (!cJSON_IsObject(j)) { cJSON_Delete(j); return false; }
    const char *st = str(j, "status");
    if (!st) { cJSON_Delete(j); return false; }
    out->state = strcmp(st, "play") == 0      ? WIIM_PLAYING
                 : strcmp(st, "pause") == 0   ? WIIM_PAUSED
                 : strcmp(st, "loading") == 0 ? WIIM_LOADING
                                              : WIIM_STOPPED;
    out->mode = num(j, "mode");
    out->position_ms = num(j, "curpos");
    out->length_ms = num(j, "totlen");
    text_or_hex(out->title, sizeof(out->title), str(j, "Title"));
    text_or_hex(out->artist, sizeof(out->artist), str(j, "Artist"));
    text_or_hex(out->album, sizeof(out->album), str(j, "Album"));
    cJSON_Delete(j);
    return true;
}

bool wiim_parse_meta(const char *json, size_t length, wiim_meta_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *j = cJSON_ParseWithLength(json, length);
    const cJSON *m = cJSON_IsObject(j) ? item(j, "metaData") : NULL;
    if (!cJSON_IsObject(m)) { cJSON_Delete(j); return false; }
    field(out->title, sizeof(out->title), str(m, "title"));
    field(out->artist, sizeof(out->artist), str(m, "artist"));
    field(out->album, sizeof(out->album), str(m, "album"));
    field(out->track_id, sizeof(out->track_id), str(m, "trackId"));
    const char *art = str(m, "albumArtURI");
    if (art && (strncmp(art, "http://", 7) == 0 || strncmp(art, "https://", 8) == 0) &&
        strlen(art) < sizeof(out->art_url) && !strpbrk(art, " \r\n\t\""))
        strcpy(out->art_url, art);
    out->sample_rate = num(m, "sampleRate");
    out->bit_depth = num(m, "bitDepth");
    cJSON_Delete(j);
    return true;
}
