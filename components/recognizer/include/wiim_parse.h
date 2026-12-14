// Parsers for the WiiM / LinkPlay HTTP API (httpapi.asp). Pure C + cJSON, host-tested.
// getPlayerStatus: status, position and length in ms; Title/Artist/Album are hex-encoded UTF-8.
// getMetaInfo: {"metaData":{title, artist, album, albumArtURI, sampleRate, bitDepth, trackId}}.
// Placeholder values such as "unknow", "un_known" and "Unknown" are returned as empty strings.
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum { WIIM_STOPPED, WIIM_PLAYING, WIIM_PAUSED, WIIM_LOADING } wiim_state_t;

typedef struct {
    wiim_state_t state;
    int mode;               // source mode (LinkPlay numbering, e.g. 10 network, 31 Spotify, 40 line-in)
    int position_ms, length_ms;
    char title[192], artist[192], album[192];
} wiim_status_t;

typedef struct {
    char title[192], artist[192], album[192], art_url[512], track_id[64];
    int sample_rate, bit_depth;
} wiim_meta_t;

// Both return false when the JSON is malformed or the expected object is missing.
bool wiim_parse_status(const char *json, size_t length, wiim_status_t *out);
bool wiim_parse_meta(const char *json, size_t length, wiim_meta_t *out);
// Decodes a hex string ("4869" -> "Hi") into out; returns false on invalid hex.
bool wiim_hex_decode(const char *hex, char *out, size_t cap);
