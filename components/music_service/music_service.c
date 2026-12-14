#include "music_service.h"
#include "app_settings.h"
#include "audio_in.h"
#include "cJSON.h"
#include "driver/jpeg_decode.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "image_pixels.h"
#include "lrc.h"
#include "lyric_match.h"
#include "mbedtls/base64.h"
#include "pcm_resample.h"
#include "sdkconfig.h"
#include "shazam_parse.h"
#include "calendar_service.h"
#include "music_net.h"
#include "pcm_prepare.h"
#include "recog_retry.h"
#include "wav.h"
#include "wiim_parse.h"
#include <ctype.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define JSON_CAP (256 * 1024)
static SemaphoreHandle_t lock;
static QueueHandle_t art_queue;
static music_snapshot_t state;
static lrc_document_t *current;
static int64_t anchor_us;
static int anchor_position_ms;
static int track_end_ms;
// true when the position comes from a streamer (WiiM): no microphone/recognition
// delay applies. frozen: playback paused, the position does not advance.
static bool anchor_exact, anchor_frozen;
static bool art_ready;
static jpeg_decoder_handle_t jpeg_engine;
static struct {
  char primary[768], fallback[768];
  uint32_t track_id;
  unsigned attempts;
  int64_t next_us;
} pending_art;
static atomic_bool manual;
static atomic_uint loop_ms, stage_ms;
static atomic_int active_stage;
static void stage(int value) {
  atomic_store(&active_stage, value);
  atomic_store(&stage_ms, (unsigned)(esp_timer_get_time() / 1000));
}
static const char *TAG = "music_service";
typedef struct {
  char title[192], artist[192];
  lrc_document_t *doc;
} cache_entry_t;
static cache_entry_t cache[20];
static unsigned cache_slot;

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
static const char *string(cJSON *j, const char *key) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
  return cJSON_IsString(v) ? v->valuestring : "";
}
static void status(const char *value, bool busy) {
  xSemaphoreTake(lock, portMAX_DELAY);
  copy(state.status, sizeof(state.status), value);
  state.busy = busy;
  xSemaphoreGive(lock);
}
static volatile bool wiim_source_active;
bool music_service_wiim_active(void) { return wiim_source_active; }
void music_service_recognize(void) {
  app_config_t cfg = app_settings_get();
  if (cfg.demo) {
    cfg.demo = false;
    app_settings_set(&cfg);
  }
  memset(&cfg, 0, sizeof(cfg));
  atomic_store(&manual, true);
  if (lock)
    status("다시 인식 요청을 받았어요", true);
  ESP_LOGI(TAG, "Manual recognition requested");
}
void music_service_snapshot(music_snapshot_t *out) {
  if (!lock) {
    memset(out, 0, sizeof(*out));
    copy(out->status, sizeof(out->status), "서비스 메모리 부족");
    return;
  }
  app_config_t c = app_settings_get();
  xSemaphoreTake(lock, portMAX_DELAY);
  *out = state;
  out->request_pending = atomic_load(&manual);
  out->connected = music_net_connected();
  int64_t ms = anchor_position_ms +
               (anchor_frozen ? 0 : (esp_timer_get_time() - anchor_us) / 1000) -
               (anchor_exact ? app_settings_get_wiim_delay() : c.lyric_delay_ms);
  if (ms < 0)
    ms = 0;
  if (ms > INT32_MAX)
    ms = INT32_MAX;
  out->position_ms = (int)ms;
  out->lyrics_ended = state.has_track && track_end_ms > 0 && ms >= track_end_ms;
  if (c.demo) {
    static const char *demo[] = {
        "조용한 방에 음악이 흐르면", "작은 바늘이 리듬을 그려요",
        "지금 이 순간을 천천히 따라", "화면에 한 줄의 빛을 남겨요",
        "이 문구는 가사 표시 시험용입니다"};
    out->has_track = true;
    out->demo = true;
    out->synced = true;
    out->duration_ms = 25000;
    out->position_ms = (int)((esp_timer_get_time() / 1000) % 25000);
    out->line_index = out->position_ms / 5000;
    copy(out->title, sizeof(out->title), "가사 표시 미리보기");
    copy(out->artist, sizeof(out->artist), "직접 작성한 시험 문구");
    copy(out->album, sizeof(out->album), "실제 인식 결과가 아닙니다");
    copy(out->status, sizeof(out->status), "미리보기 모드");
    for (int i = 0; i < 7; i++) {
      int index = out->line_index + i - 3;
      copy(out->lines[i], sizeof(out->lines[i]),
           index >= 0 && index < 5 ? demo[index] : "");
    }
  } else if (current) {
    out->synced = current->synced;
    if (!current->synced && anchor_exact && state.duration_ms > 0 && current->count) {
      // Plain lyrics with an exact position (WiiM): spread the lines over the
      // song instead of 5 s per line from the moment the track was announced.
      int64_t idx = ms * (int64_t)current->count / state.duration_ms;
      out->line_index = idx < 0 ? 0 : idx >= (int64_t)current->count ? (int)current->count - 1 : (int)idx;
    } else {
      out->line_index = lrc_current_line(
          current,
          current->synced ? ms : (esp_timer_get_time() - anchor_us) / 1000);
    }
    for (int i = 0; i < 7; i++)
      copy(out->lines[i], sizeof(out->lines[i]),
           lrc_line_text(current, out->line_index + i - 3));
  } else {
    out->line_index = -1;
    for (int i = 0; i < 7; i++)
      out->lines[i][0] = 0;
  }
  xSemaphoreGive(lock);
}
bool music_service_take_art(music_art_t *out) {
  return art_queue && xQueueReceive(art_queue, out, 0) == pdTRUE;
}
typedef struct {
  uint8_t *data;
  size_t size, cap;
} response_t;
static esp_err_t http_event(esp_http_client_event_t *e) {
  response_t *r = e->user_data;
  if (e->event_id == HTTP_EVENT_ON_DATA) {
    if (e->data_len < 0 || (size_t)e->data_len >= r->cap - r->size)
      return ESP_ERR_NO_MEM;
    memcpy(r->data + r->size, e->data, e->data_len);
    r->size += e->data_len;
    r->data[r->size] = 0;
  }
  return ESP_OK;
}
static uint8_t *get(const char *url, size_t capacity, size_t *length,
                    int *http_status) {
  *length = 0;
  *http_status = 0;
  if (strncmp(url, "https://", 8) != 0)
    return NULL;
  response_t r = {.data = heap_caps_malloc(capacity + 1, MALLOC_CAP_SPIRAM),
                  .cap = capacity + 1};
  if (!r.data)
    return NULL;
  r.data[0] = 0;
  esp_http_client_config_t c = {.url = url,
                                .timeout_ms = 15000,
                                .crt_bundle_attach = esp_crt_bundle_attach,
                                .user_agent = "UVLyricMeter/0.2 (ESP32-P4)",
                                .event_handler = http_event,
                                .user_data = &r,
                                .buffer_size = 4096};
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) {
    free(r.data);
    return NULL;
  }
  esp_err_t err = esp_http_client_perform(h);
  *http_status = esp_http_client_get_status_code(h);
  esp_http_client_cleanup(h);
  if (err != ESP_OK || *http_status != 200) {
    free(r.data);
    return NULL;
  }
  *length = r.size;
  return r.data;
}
static char *audd_upload(const app_config_t *cfg, const uint8_t *wav,
                         size_t bytes) {
  const char *boundary = "uv-lyric-meter-8fbe03721d";
  char prefix[768];
  int n = snprintf(
      prefix, sizeof(prefix),
      "--%s\r\nContent-Disposition: form-data; "
      "name=\"api_token\"\r\n\r\n%s\r\n--%s\r\nContent-Disposition: form-data; "
      "name=\"return\"\r\n\r\napple_music,spotify\r\n--%s\r\nContent-"
      "Disposition: form-data; name=\"file\"; "
      "filename=\"recording.wav\"\r\nContent-Type: audio/wav\r\n\r\n",
      boundary, cfg->audd_token, boundary, boundary);
  char tail[64];
  int tail_n = snprintf(tail, sizeof(tail), "\r\n--%s--\r\n", boundary);
  if (n < 0 || (size_t)n >= sizeof(prefix))
    return NULL;
  size_t upload_size = (size_t)n + bytes + (size_t)tail_n;
  uint8_t *upload = heap_caps_malloc(upload_size, MALLOC_CAP_SPIRAM);
  response_t response = {.data =
                             heap_caps_malloc(JSON_CAP + 1, MALLOC_CAP_SPIRAM),
                         .cap = JSON_CAP + 1};
  if (!upload || !response.data) {
    free(upload);
    free(response.data);
    memset(prefix, 0, sizeof(prefix));
    return NULL;
  }
  memcpy(upload, prefix, n);
  memcpy(upload + n, wav, bytes);
  memcpy(upload + n + bytes, tail, tail_n);
  memset(prefix, 0, sizeof(prefix));
  response.data[0] = 0;
  esp_http_client_config_t c = {.url = "https://api.audd.io/",
                                .method = HTTP_METHOD_POST,
                                .timeout_ms = 25000,
                                .crt_bundle_attach = esp_crt_bundle_attach,
                                .buffer_size = 4096,
                                .user_agent = "UVLyricMeter/0.2 (ESP32-P4)",
                                .event_handler = http_event,
                                .user_data = &response,
                                .disable_auto_redirect = true};
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) {
    memset(upload, 0, upload_size);
    free(upload);
    free(response.data);
    return NULL;
  }
  char content_type[96];
  snprintf(content_type, sizeof(content_type),
           "multipart/form-data; boundary=%s", boundary);
  esp_http_client_set_header(h, "Content-Type", content_type);
  esp_http_client_set_post_field(h, (const char *)upload, (int)upload_size);
  ESP_LOGI(
      TAG, "Before recognition TLS: internal free=%u largest=%u",
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL |
                                                 MALLOC_CAP_8BIT));
  esp_err_t err = esp_http_client_perform(h);
  int http_status = esp_http_client_get_status_code(h);
  ESP_LOGI(TAG,
           "Recognition HTTP status: %d, response bytes: %u, transport: %s",
           http_status, (unsigned)response.size, esp_err_to_name(err));
  esp_http_client_cleanup(h);
  memset(upload, 0, upload_size);
  free(upload);
  if (err != ESP_OK || http_status != 200 || response.size == 0) {
    free(response.data);
    return NULL;
  }
  return (char *)response.data;
}

static void encode(char *out, size_t cap, const char *text) {
  static const char hex[] = "0123456789ABCDEF";
  size_t used = 0;
  for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
    if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
      if (used + 1 >= cap)
        break;
      out[used++] = *p;
    } else {
      if (used + 3 >= cap)
        break;
      out[used++] = '%';
      out[used++] = hex[*p >> 4];
      out[used++] = hex[*p & 15];
    }
  }
  out[used] = 0;
}
// Alternative spellings of the current track from AudD's Apple Music and
// Spotify blocks (often the original Hangul). Worker task only.
static char alt_title[2][192], alt_artist[2][192];
// Runs one LRCLIB search and keeps the best-scoring candidate in *best.
static void search_once(const char *url, const lyric_want_t *want,
                        bool artist_only, cJSON **best, double *best_score) {
  size_t length;
  int code;
  uint8_t *body = get(url, JSON_CAP, &length, &code);
  ESP_LOGI(TAG, "Lyrics search%s HTTP status: %d, response bytes: %u",
           artist_only ? " (artist)" : "", code, (unsigned)length);
  cJSON *json = body ? cJSON_Parse((char *)body) : NULL;
  free(body);
  cJSON *item, *list = cJSON_IsArray(json) ? json : NULL;
  cJSON_ArrayForEach(item, list) {
    cJSON *duration = cJSON_GetObjectItemCaseSensitive(item, "duration");
    double score = lyric_candidate_score(
        want, string(item, "trackName"), string(item, "artistName"),
        cJSON_IsNumber(duration) ? duration->valuedouble : 0,
        *string(item, "syncedLyrics") != 0, artist_only);
    if (score < 0 || (!*string(item, "syncedLyrics") &&
                      !*string(item, "plainLyrics")))
      continue;
    ESP_LOGI(TAG, "Lyrics candidate accepted: %s / %s (score %.1f)",
             string(item, "trackName"), string(item, "artistName"), score);
    if (score < *best_score) {
      cJSON_Delete(*best);
      *best = cJSON_Duplicate(item, true);
      *best_score = score;
    }
  }
  cJSON_Delete(json);
}
// Fallback when the exact lookup misses: spelling-tolerant searches using the
// recognized names, their Apple/Spotify spellings, the title alone and finally
// the artist alone (matched by duration). Stops at the first synced match.
static cJSON *search_lyrics(const music_snapshot_t *track, const char *artist,
                            const char *title) {
  lyric_want_t want = {
      {track->title, alt_title[0], alt_title[1]},
      {track->artist, alt_artist[0], alt_artist[1]},
      track->duration_ms > 0 ? track->duration_ms / 1000.0 : 0};
  static char url[2048], a2[576], t2[576];
  cJSON *best = NULL;
  double score = 1e9;
  snprintf(url, sizeof(url), "https://lrclib.net/api/search?q=%s%%20%s", artist,
           title);
  search_once(url, &want, false, &best, &score);
  for (int i = 0; i < 2 && score >= 10; i++) {
    if (!*alt_title[i] || !strcmp(alt_title[i], track->title))
      continue;
    encode(t2, sizeof(t2), alt_title[i]);
    encode(a2, sizeof(a2), *alt_artist[i] ? alt_artist[i] : track->artist);
    snprintf(url, sizeof(url), "https://lrclib.net/api/search?q=%s%%20%s", a2,
             t2);
    search_once(url, &want, false, &best, &score);
    break; // one alternative spelling search is enough
  }
  if (score >= 10) {
    snprintf(url, sizeof(url), "https://lrclib.net/api/search?track_name=%s",
             title);
    search_once(url, &want, false, &best, &score);
  }
  if (score >= 10 && want.duration_s > 0) {
    const char *who = artist;
    for (int i = 0; i < 2; i++) // prefer an Apple/Spotify spelling that differs
      if (*alt_artist[i] && strcmp(alt_artist[i], track->artist)) {
        encode(a2, sizeof(a2), alt_artist[i]);
        who = a2;
        break;
      }
    snprintf(url, sizeof(url), "https://lrclib.net/api/search?q=%s", who);
    search_once(url, &want, true, &best, &score);
  }
  return best;
}
static lrc_document_t *load_lyrics(const music_snapshot_t *track) {
  for (int i = 0; i < 20; i++)
    if (cache[i].doc && strcmp(cache[i].title, track->title) == 0 &&
        strcmp(cache[i].artist, track->artist) == 0)
      return cache[i].doc;
  char title[576], artist[576], album[576], url[2048];
  encode(title, sizeof(title), track->title);
  encode(artist, sizeof(artist), track->artist);
  encode(album, sizeof(album), track->album);
  int n = snprintf(url, sizeof(url),
                   "https://lrclib.net/api/get?track_name=%s&artist_name=%s",
                   title, artist);
  // Shazam may not report an album; send album_name only when it is known.
  if (*album && n > 0 && (size_t)n < sizeof(url))
    n += snprintf(url + n, sizeof(url) - n, "&album_name=%s", album);
  if (track->duration_ms > 0 && n > 0 && (size_t)n < sizeof(url))
    snprintf(url + n, sizeof(url) - n, "&duration=%d",
             track->duration_ms / 1000);
  size_t length;
  int code;
  uint8_t *body = get(url, JSON_CAP, &length, &code);
  ESP_LOGI(TAG, "Lyrics lookup HTTP status: %d, response bytes: %u", code,
           (unsigned)length);
  cJSON *json = body ? cJSON_Parse((char *)body) : NULL;
  free(body);
  if (!json && code == 404)
    json = search_lyrics(track, artist, title);
  else if (json && !*string(json, "syncedLyrics")) {
    // get matched an entry without timestamps: another LRCLIB entry for the
    // same song (other spelling/album) often has synced lyrics.
    cJSON *alt = search_lyrics(track, artist, title);
    if (alt && *string(alt, "syncedLyrics")) {
      ESP_LOGI(TAG, "Lyrics: plain match replaced by synced search result");
      cJSON_Delete(json);
      json = alt;
    } else {
      cJSON_Delete(alt);
    }
  }
  lrc_document_t *doc = heap_caps_malloc(sizeof(*doc), MALLOC_CAP_SPIRAM);
  const char *text = string(json, "syncedLyrics");
  if (!*text)
    text = string(json, "plainLyrics");
  if (!doc || !*text || !lrc_parse(doc, text)) {
    free(doc);
    cJSON_Delete(json);
    return NULL;
  }
  cJSON_Delete(json);
  unsigned slot = cache_slot++ % 20;
  xSemaphoreTake(lock, portMAX_DELAY);
  if (current == cache[slot].doc)
    current = NULL;
  free(cache[slot].doc);
  cache[slot].doc = doc;
  copy(cache[slot].title, sizeof(cache[slot].title), track->title);
  copy(cache[slot].artist, sizeof(cache[slot].artist), track->artist);
  xSemaphoreGive(lock);
  return doc;
}
extern const uint8_t jpeg_test_start[] asm("_binary_jpeg_color_test_jpg_start");
extern const uint8_t jpeg_test_end[] asm("_binary_jpeg_color_test_jpg_end");
static bool decode_jpeg(const uint8_t *jpeg, size_t bytes, music_art_t *image) {
  jpeg_decode_picture_info_t info;
  if (jpeg_decoder_get_info(jpeg, bytes, &info) != ESP_OK || !info.width ||
      !info.height || info.width > 1024 || info.height > 1024)
    return false;
  image->width = info.width;
  image->height = info.height;
  image->stride = ((info.width + 15) & ~15) * 2;
  size_t size = (size_t)image->stride * ((info.height + 15) & ~15),
         allocated = 0;
  jpeg_decode_memory_alloc_cfg_t allocation = {
      .buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER};
  image->pixels = jpeg_alloc_decoder_mem(size, &allocation, &allocated);
  if (!image->pixels)
    return false;
  esp_err_t err = jpeg_engine ? ESP_OK : ESP_ERR_NO_MEM;
  if (err == ESP_OK) {
    jpeg_decode_cfg_t dc = {.output_format = JPEG_DECODE_OUT_FORMAT_RGB565,
                            .rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_RGB,
                            .conv_std = JPEG_YUV_RGB_CONV_STD_BT601};
    uint32_t written = 0;
    err = jpeg_decoder_process(jpeg_engine, &dc, jpeg, bytes, image->pixels,
                               allocated, &written);
  }
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "JPEG decode failed: %s", esp_err_to_name(err));
    free(image->pixels);
    image->pixels = NULL;
    return false;
  }
  image_rgb565_native(image->pixels,
                      (size_t)image->stride * ((image->height + 15) & ~15));
  return true;
}
static void jpeg_self_test(void) {
  music_art_t image = {0};
  if (!decode_jpeg(jpeg_test_start, jpeg_test_end - jpeg_test_start, &image)) {
    ESP_LOGE(TAG, "JPEG color self-test decode failed");
    return;
  }
  const uint16_t *pixels = (const uint16_t *)image.pixels;
  int stride = image.stride / 2;
  uint16_t r = pixels[16 * stride + 16], g = pixels[16 * stride + 48],
           b = pixels[48 * stride + 16];
  bool ok = (r & 0xf800) > 0xe000 && (r & 0x07e0) < 0x0100 && (r & 31) < 4 &&
            (g & 0x07e0) > 0x0600 && (b & 31) > 27 && (b & 0xf800) < 0x2000;
  ESP_LOGI(TAG, "JPEG RGB565 color self-test %s: R=%04x G=%04x B=%04x",
           ok ? "PASS" : "FAIL", r, g, b);
  free(image.pixels);
}
static bool art(const char *url, uint32_t track_id) {
  if (!*url)
    return false;
  size_t bytes;
  int code;
  uint8_t *jpeg = get(url, 1024 * 1024, &bytes, &code);
  if (!jpeg) {
    ESP_LOGW(TAG, "Album art download failed, HTTP %d", code);
    return false;
  }
  music_art_t image = {.track_id = track_id};
  bool ok = decode_jpeg(jpeg, bytes, &image);
  free(jpeg);
  if (!ok)
    return false;
  music_art_t old;
  if (xQueueReceive(art_queue, &old, 0) == pdTRUE)
    free(old.pixels);
  if (xQueueSend(art_queue, &image, 0) == pdTRUE) {
    ESP_LOGI(TAG, "Album art decoded: %d x %d stride=%d track=%u", image.width,
             image.height, image.stride, (unsigned)track_id);
    return true;
  }
  free(image.pixels);
  return false;
}
static void retry_artwork(void) {
  if (!pending_art.next_us || esp_timer_get_time() < pending_art.next_us)
    return;
  xSemaphoreTake(lock, portMAX_DELAY);
  bool stale = state.track_id != pending_art.track_id || art_ready;
  xSemaphoreGive(lock);
  if (stale) { pending_art.next_us = 0; return; }
  stage(5);
  pending_art.attempts++;
  ESP_LOGI(TAG, "Album art attempt %u, primary=%d fallback=%d",
           pending_art.attempts, pending_art.primary[0] != 0,
           pending_art.fallback[0] != 0);
  bool decoded = art(pending_art.primary, pending_art.track_id);
  if (!decoded && pending_art.fallback[0] &&
      strcmp(pending_art.primary, pending_art.fallback) != 0)
    decoded = art(pending_art.fallback, pending_art.track_id);
  xSemaphoreTake(lock, portMAX_DELAY);
  if (state.track_id == pending_art.track_id) art_ready = decoded;
  xSemaphoreGive(lock);
  pending_art.next_us = !decoded && pending_art.attempts < 3
                            ? esp_timer_get_time() + 5000000 : 0;
  if (pending_art.next_us)
    ESP_LOGW(TAG, "Album art retry queued without another recognition request");
}
static int timecode(const char *value) {
  int minutes;
  double seconds;
  char extra;
  if (sscanf(value, "%d:%lf%c", &minutes, &seconds, &extra) != 2 ||
      minutes < 0 || minutes > 1440 || seconds < 0 || seconds >= 60 ||
      !isfinite(seconds))
    return 0;
  return minutes * 60000 + (int)(seconds * 1000);
}
static void yield_cpu(void) { vTaskDelay(1); }
typedef enum {
  REQUEST_MATCHED,
  REQUEST_NO_MATCH,
  REQUEST_TEMP_ERROR,
  REQUEST_AUTH_ERROR,
  REQUEST_NOT_READY,
  REQUEST_OLD_TRACK,
  REQUEST_SHAZAM_UNAVAILABLE // internal: quota/auth, try the AudD fallback
} request_result_t;
// Provider-independent recognition result consumed by apply_match().
typedef struct {
  music_snapshot_t track;
  int position_ms;  // song position at start_us
  int64_t start_us; // esp_timer time of the first uploaded sample
  char artwork[768], fallback_art[768];
  bool exact; // position reported by the streamer itself (WiiM)
} match_t;

// ---- Shazam (RapidAPI apidojo, songs/v2/detect) ----------------------------
#define SHAZAM_RATE 44100
#define SHAZAM_RAW_LIMIT (480 * 1024) // documented limit: raw bytes < 500 KB
static int64_t shazam_blocked_until;
static const char *shazam_blocked_status = "";
static atomic_uint shazam_session_requests;
static int shazam_month(void) {
  time_t now = time(NULL);
  struct tm tm;
  localtime_r(&now, &tm);
  return (tm.tm_year + 1900) * 100 + tm.tm_mon + 1;
}
// True when Shazam may be used now; otherwise *why is a Korean status line
// (empty when there is simply no key).
static bool shazam_usable(const char **why) {
  *why = "";
  if (!app_settings_has_rapidapi_key())
    return false;
  if (esp_timer_get_time() < shazam_blocked_until) {
    *why = shazam_blocked_status;
    return false;
  }
#if CONFIG_MUSIC_SERVICE_SHAZAM_MONTHLY_LIMIT > 0
  if (app_settings_shazam_usage(shazam_month(), false) >=
      CONFIG_MUSIC_SERVICE_SHAZAM_MONTHLY_LIMIT) {
    *why = "이번 달 Shazam 사용량을 다 썼어요";
    return false;
  }
#endif
  return true;
}
static void shazam_block(const char *why) {
  shazam_blocked_status = why;
  shazam_blocked_until = esp_timer_get_time() +
                         (int64_t)CONFIG_MUSIC_SERVICE_SHAZAM_BLOCK_S * 1000000;
}
static char *shazam_upload(const char *b64, size_t length, int *http_status) {
  *http_status = 0;
  char key[APP_RAPIDAPI_KEY_CAP];
  if (!app_settings_get_rapidapi_key(key, sizeof(key)))
    return NULL;
  response_t response = {.data =
                             heap_caps_malloc(JSON_CAP + 1, MALLOC_CAP_SPIRAM),
                         .cap = JSON_CAP + 1};
  if (!response.data) {
    memset(key, 0, sizeof(key));
    return NULL;
  }
  response.data[0] = 0;
  esp_http_client_config_t c = {
      .url = "https://shazam.p.rapidapi.com/songs/v2/detect"
             "?timezone=Asia%2FSeoul&locale=ko-KR",
      .method = HTTP_METHOD_POST,
      .timeout_ms = 25000,
      .crt_bundle_attach = esp_crt_bundle_attach,
      .buffer_size = 4096,
      .user_agent = "UVLyricMeter/0.2 (ESP32-P4)",
      .event_handler = http_event,
      .user_data = &response,
      .disable_auto_redirect = true};
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) {
    memset(key, 0, sizeof(key));
    free(response.data);
    return NULL;
  }
  esp_http_client_set_header(h, "Content-Type", "text/plain");
  esp_http_client_set_header(h, "X-RapidAPI-Key", key);
  esp_http_client_set_header(h, "X-RapidAPI-Host", "shazam.p.rapidapi.com");
  memset(key, 0, sizeof(key)); // the client keeps its own header copy
  esp_http_client_set_post_field(h, b64, (int)length);
  unsigned used = app_settings_shazam_usage(shazam_month(), true);
  atomic_fetch_add(&shazam_session_requests, 1);
  ESP_LOGI(TAG, "Shazam request %u this month (upload %u bytes base64)", used,
           (unsigned)length);
  esp_err_t err = esp_http_client_perform(h);
  *http_status = esp_http_client_get_status_code(h);
  ESP_LOGI(TAG, "Shazam HTTP status: %d, response bytes: %u, transport: %s",
           *http_status, (unsigned)response.size, esp_err_to_name(err));
  esp_http_client_delete_header(h, "X-RapidAPI-Key");
  esp_http_client_cleanup(h);
  if (err != ESP_OK || *http_status != 200) {
    free(response.data);
    return NULL;
  }
  return (char *)response.data;
}
static request_result_t shazam_request(const int16_t *pcm, size_t samples,
                                       uint32_t rate, int64_t start_us,
                                       match_t *m) {
  size_t clip = (size_t)rate * CONFIG_MUSIC_SERVICE_SHAZAM_CLIP_S;
  if (clip > samples)
    clip = samples;
  // Upload only the newest part of the 8 s capture.
  const int16_t *tail = pcm + (samples - clip);
  m->start_us = start_us + (int64_t)(samples - clip) * 1000000 / rate;
  size_t count = pcm_resample_count(clip, rate, SHAZAM_RATE);
  size_t raw_bytes = count * 2, b64_cap = 4 * ((raw_bytes + 2) / 3) + 1;
  if (!count || raw_bytes > SHAZAM_RAW_LIMIT) {
    status("Shazam 녹음 길이 설정을 확인해 주세요", false);
    return REQUEST_TEMP_ERROR;
  }
  stage(2);
  uint8_t *raw = heap_caps_malloc(raw_bytes, MALLOC_CAP_SPIRAM);
  unsigned char *b64 = heap_caps_malloc(b64_cap, MALLOC_CAP_SPIRAM);
  bool ok = raw && b64 &&
            pcm_resample_s16le(raw, raw_bytes, tail, clip, rate, SHAZAM_RATE,
                               yield_cpu);
  // Encode in 3-byte-aligned chunks (identical output) and yield in between.
  size_t written = 0;
  for (size_t done = 0; ok && done < raw_bytes;) {
    size_t chunk = raw_bytes - done < 3 * 4096 ? raw_bytes - done : 3 * 4096,
           olen = 0;
    ok = mbedtls_base64_encode(b64 + written, b64_cap - written, &olen,
                               raw + done, chunk) == 0;
    written += olen;
    done += chunk;
    yield_cpu();
  }
  free(raw);
  if (!ok) {
    free(b64);
    status("메모리가 부족해 인식하지 못했어요", false);
    return REQUEST_TEMP_ERROR;
  }
  stage(3);
  int http_status;
  char *body = shazam_upload((const char *)b64, written, &http_status);
  free(b64);
  if (http_status == 401 || http_status == 403 || http_status == 429) {
    // 429: monthly/rate quota; 403: not subscribed; 401: bad key.
    shazam_block(http_status == 429 ? "Shazam 무료 사용량을 다 썼어요"
                                    : "RapidAPI 키 또는 구독을 확인해 주세요");
    ESP_LOGW(TAG, "Shazam unavailable (HTTP %d); paused for %d s",
             http_status, CONFIG_MUSIC_SERVICE_SHAZAM_BLOCK_S);
    return REQUEST_SHAZAM_UNAVAILABLE;
  }
  if (http_status == 204) {
    status("곡을 찾지 못했어요", false);
    return REQUEST_NO_MATCH;
  }
  if (!body) {
    status(http_status ? "곡 인식 서비스 오류" : "인식 서버 연결에 실패했어요",
           false);
    return REQUEST_TEMP_ERROR;
  }
  shazam_track_t *t = heap_caps_malloc(sizeof(*t), MALLOC_CAP_SPIRAM);
  shazam_parse_result_t parsed =
      t ? shazam_parse(body, strlen(body), t) : SHAZAM_PARSE_ERROR;
  free(body);
  if (parsed != SHAZAM_PARSE_MATCH) {
    free(t);
    // An empty object is also how "no match" may look; treat it as such.
    status(parsed == SHAZAM_PARSE_NO_MATCH ? "곡을 찾지 못했어요"
                                           : "인식 응답을 읽지 못했어요",
           false);
    return parsed == SHAZAM_PARSE_NO_MATCH ? REQUEST_NO_MATCH
                                           : REQUEST_TEMP_ERROR;
  }
  m->track.has_track = true;
  copy(m->track.title, sizeof(m->track.title), t->title);
  copy(m->track.artist, sizeof(m->track.artist), t->artist);
  copy(m->track.album, sizeof(m->track.album), t->album);
  copy(m->track.release, sizeof(m->track.release), t->release);
  copy(m->artwork, sizeof(m->artwork), *t->cover ? t->cover : t->cover_hq);
  copy(m->fallback_art, sizeof(m->fallback_art), t->cover_hq);
  m->position_ms = t->offset_ms;
  free(t);
  // Shazam has no Apple Music/Spotify blocks with alternative spellings.
  memset(alt_title, 0, sizeof(alt_title));
  memset(alt_artist, 0, sizeof(alt_artist));
  ESP_LOGI(TAG, "Recognized (Shazam): %s / %s, offset %d ms", m->track.title,
           m->track.artist, m->position_ms);
  return REQUEST_MATCHED;
}

// ---- AudD -------------------------------------------------------------------
static request_result_t audd_request(const app_config_t *cfg,
                                     const int16_t *pcm, size_t samples,
                                     uint32_t rate, int64_t start_us,
                                     match_t *m) {
  m->start_us = start_us;
  size_t bytes = wav_size(samples, rate);
  uint8_t *wav = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  stage(2);
  bool encoded = wav && wav_encode_16k_cooperative(wav, bytes, pcm, samples,
                                                   rate, yield_cpu);
  stage(3);
  char *body = encoded ? audd_upload(cfg, wav, bytes) : NULL;
  free(wav);
  bool received = body != NULL;
  cJSON *json = body ? cJSON_Parse(body) : NULL;
  free(body);
  if (!json) {
    status(received ? "인식 응답을 읽지 못했어요"
                    : "인식 서버 연결에 실패했어요",
           false);
    return REQUEST_TEMP_ERROR;
  }
  cJSON *error = cJSON_GetObjectItemCaseSensitive(json, "error");
  cJSON *error_code = cJSON_GetObjectItemCaseSensitive(error, "error_code");
  int code = cJSON_IsNumber(error_code) ? error_code->valueint : 0;
  if (strcmp(string(json, "status"), "error") == 0) {
    ESP_LOGW(TAG, "Recognition API error code: %d", code);
    cJSON_Delete(json);
    status(code == 900 || code == 901 ? "AudD 토큰을 확인해 주세요"
                                      : "곡 인식 서비스 오류",
           false);
    return code == 900 || code == 901 ? REQUEST_AUTH_ERROR : REQUEST_TEMP_ERROR;
  }
  cJSON *result = cJSON_GetObjectItemCaseSensitive(json, "result");
  if (strcmp(string(json, "status"), "success") != 0 ||
      !cJSON_IsObject(result) || !*string(result, "title")) {
    cJSON_Delete(json);
    status("곡을 찾지 못했어요", false);
    return REQUEST_NO_MATCH;
  }
  music_snapshot_t *track = &m->track;
  track->has_track = true;
  copy(track->title, sizeof(track->title), string(result, "title"));
  copy(track->artist, sizeof(track->artist), string(result, "artist"));
  copy(track->album, sizeof(track->album), string(result, "album"));
  copy(track->release, sizeof(track->release), string(result, "release_date"));
  cJSON *apple = cJSON_GetObjectItemCaseSensitive(result, "apple_music"),
        *spotify = cJSON_GetObjectItemCaseSensitive(result, "spotify"),
        *duration = cJSON_GetObjectItemCaseSensitive(apple, "durationInMillis");
  if (!cJSON_IsNumber(duration))
    duration = cJSON_GetObjectItemCaseSensitive(spotify, "duration_ms");
  if (cJSON_IsNumber(duration) && duration->valuedouble > 0 &&
      duration->valuedouble < 86400000)
    track->duration_ms = (int)duration->valuedouble;
  copy(alt_title[0], sizeof(alt_title[0]), string(apple, "name"));
  copy(alt_artist[0], sizeof(alt_artist[0]), string(apple, "artistName"));
  copy(alt_title[1], sizeof(alt_title[1]), string(spotify, "name"));
  copy(alt_artist[1], sizeof(alt_artist[1]),
       string(cJSON_GetArrayItem(
                  cJSON_GetObjectItemCaseSensitive(spotify, "artists"), 0),
              "name"));
  ESP_LOGI(TAG, "Recognized: %s / %s (apple: %s / %s, spotify: %s / %s)",
           track->title, track->artist, alt_title[0], alt_artist[0],
           alt_title[1], alt_artist[1]);
  m->position_ms = timecode(string(result, "timecode"));
  cJSON *aw = cJSON_GetObjectItemCaseSensitive(apple, "artwork");
  const char *template = string(aw, "url");
  if (*template) {
    size_t used = 0;
    while (*template && used + 5 < sizeof(m->artwork)) {
      if (strncmp(template, "{w}", 3) == 0 ||
          strncmp(template, "{h}", 3) == 0) {
        memcpy(m->artwork + used, "400", 3);
        used += 3;
        template += 3;
      } else
        m->artwork[used++] = *template++;
    }
    m->artwork[used] = 0;
  }
  cJSON *album = cJSON_GetObjectItemCaseSensitive(spotify, "album"),
        *images = cJSON_GetObjectItemCaseSensitive(album, "images");
  cJSON *image =
      cJSON_GetArrayItem(images, cJSON_GetArraySize(images) > 1 ? 1 : 0);
  copy(m->fallback_art, sizeof(m->fallback_art), string(image, "url"));
  cJSON_Delete(json);
  return REQUEST_MATCHED;
}

// Publishes a match: track state, lyrics (LRCLIB) and the artwork queue.
static request_result_t apply_match(match_t *m, bool waiting_next) {
  const music_snapshot_t *track = &m->track;
  int position = m->position_ms;
  int64_t start = m->start_us;
  xSemaphoreTake(lock, portMAX_DELAY);
  bool same = strcmp(state.title, track->title) == 0 &&
              strcmp(state.artist, track->artist) == 0;
  int candidate_position =
      position + (int)((esp_timer_get_time() - start) / 1000);
  if (waiting_next && same && candidate_position > 15000) {
    xSemaphoreGive(lock);
    status("이전 곡이 들려요 · 다음 곡을 기다리는 중…", false);
    return REQUEST_OLD_TRACK;
  }
  if (!same) {
    uint32_t id = state.track_id + 1;
    state = *track;
    state.track_id = id;
    current = NULL;
    track_end_ms = 0;
    art_ready = false;
  }
  uint32_t track_id = state.track_id;
  bool need_art = !art_ready;
  anchor_position_ms = position;
  anchor_us = start;
  anchor_exact = m->exact;
  anchor_frozen = false;
  state.recognized_us = esp_timer_get_time();
  copy(state.status, sizeof(state.status), "가사를 찾는 중…");
  state.busy = true;
  xSemaphoreGive(lock);
  stage(4);
  lrc_document_t *doc = load_lyrics(track);
  xSemaphoreTake(lock, portMAX_DELAY);
  if (doc || !same)
    current = doc;
  track_end_ms = lrc_end_ms(current, state.duration_ms);
  state.busy = false;
  const char *lyric_state = doc ? (doc->synced ? "시간 가사" : "일반 가사 · 자동 스크롤")
                                : "가사 정보 없음";
  if (m->exact)
    snprintf(state.status, sizeof(state.status), "WiiM · %s", lyric_state);
  else
    copy(state.status, sizeof(state.status), lyric_state);
  xSemaphoreGive(lock);
  ESP_LOGI(TAG, "Recognition succeeded; lyrics=%s",
           doc ? (doc->synced ? "synced" : "plain") : "none");
  stage(5);
  if (need_art) {
    copy(pending_art.primary, sizeof(pending_art.primary), m->artwork);
    copy(pending_art.fallback, sizeof(pending_art.fallback), m->fallback_art);
    pending_art.track_id = track_id;
    pending_art.attempts = 0;
    pending_art.next_us =
        (*m->artwork || *m->fallback_art) ? esp_timer_get_time() : 0;
    if (!pending_art.next_us)
      ESP_LOGW(TAG, "Recognition metadata has no album art URL");
    retry_artwork();
  }
  ESP_LOGI(TAG, "Recognition worker stack minimum free: %u bytes",
           (unsigned)uxTaskGetStackHighWaterMark(NULL));
  return REQUEST_MATCHED;
}

// ---- WiiM / LinkPlay streamer on the LAN -----------------------------------
// The streamer answers httpapi.asp over HTTPS with a self-signed LinkPlay
// certificate and requires the shared LinkPlay client certificate (mTLS, as used
// by python-linkplay / Home Assistant). The server certificate is pinned, so
// verification stays on; only the CN check is skipped (the cert names
// www.linkplay.com, not the device IP).
extern const char wiim_server_pem[] asm("_binary_wiim_server_pem_start");
extern const char linkplay_client_crt[] asm("_binary_linkplay_client_crt_start");
extern const char linkplay_client_key[] asm("_binary_linkplay_client_key_start");

static struct {
  bool active;           // WiiM is supplying the current track (mirrored in wiim_source_active)
  char key[400];         // title|artist of the published track
  int64_t next_poll;
  unsigned failures;
  bool logged_error;
} wiim;

static char *wiim_get(const char *host, const char *command, size_t *length) {
  char url[160];
  snprintf(url, sizeof(url), "https://%s/httpapi.asp?command=%s", host, command);
  response_t r = {.data = heap_caps_malloc(8193, MALLOC_CAP_SPIRAM), .cap = 8193};
  if (!r.data)
    return NULL;
  r.data[0] = 0;
  esp_http_client_config_t c = {.url = url,
                                .timeout_ms = 2500,
                                .cert_pem = wiim_server_pem,
                                .client_cert_pem = linkplay_client_crt,
                                .client_key_pem = linkplay_client_key,
                                .skip_cert_common_name_check = true,
                                .event_handler = http_event,
                                .user_data = &r,
                                .buffer_size = 2048};
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) {
    free(r.data);
    return NULL;
  }
  esp_err_t err = esp_http_client_perform(h);
  int code = esp_http_client_get_status_code(h);
  esp_http_client_cleanup(h);
  if (err != ESP_OK || code != 200 || !r.size) {
    if (!wiim.logged_error)
      ESP_LOGW(TAG, "WiiM %s failed: %s HTTP %d", command, esp_err_to_name(err), code);
    wiim.logged_error = true;
    free(r.data);
    return NULL;
  }
  wiim.logged_error = false;
  *length = r.size;
  return (char *)r.data;
}

// Free cover lookup (iTunes Search API, no key) when the streamer has no art URL.
static void itunes_art(const char *title, const char *artist, char *out, size_t cap) {
  out[0] = 0;
  char term[400], q[1200], url[1400];
  snprintf(term, sizeof(term), "%s %s", artist, title);
  encode(q, sizeof(q), term);
  snprintf(url, sizeof(url),
           "https://itunes.apple.com/search?term=%s&entity=song&limit=1", q);
  size_t n;
  int code;
  uint8_t *body = get(url, 64 * 1024, &n, &code);
  if (!body)
    return;
  cJSON *j = cJSON_ParseWithLength((const char *)body, n);
  free(body);
  cJSON *results = cJSON_GetObjectItemCaseSensitive(j, "results");
  const char *a = string(cJSON_GetArrayItem(results, 0), "artworkUrl100");
  if (a && strncmp(a, "https://", 8) == 0 && strlen(a) + 8 < cap) {
    // ".../100x100bb.jpg" -> 600x600
    const char *size = strstr(a, "100x100");
    if (size) {
      size_t pre = (size_t)(size - a);
      snprintf(out, cap, "%.*s600x600%s", (int)pre, a, size + 7);
    } else {
      copy(out, cap, a);
    }
  }
  cJSON_Delete(j);
}

// Polls the streamer about once a second. Returns true while it is playing (or
// paused on) a track with metadata, in which case microphone recognition pauses.
static bool wiim_poll(void) {
  char host[64];
  if (!app_settings_get_wiim_host(host, sizeof(host)) || !music_net_connected()) {
    wiim.active = false;
    return false;
  }
  int64_t now = esp_timer_get_time();
  if (now < wiim.next_poll)
    return wiim.active;
  int64_t sent = now;
  size_t n;
  char *body = wiim_get(host, "getPlayerStatus", &n);
  int64_t received = esp_timer_get_time();
  wiim_status_t st;
  bool ok = body && wiim_parse_status(body, n, &st);
  free(body);
  if (!ok) {
    // back off up to 10 s while the streamer is unreachable
    wiim.failures++;
    wiim.next_poll = received + (wiim.failures < 5 ? 2000000 : 10000000);
    wiim.active = false;
    return false;
  }
  wiim.failures = 0;
  wiim.next_poll = received + 1000000;
  bool playing = st.state == WIIM_PLAYING || st.state == WIIM_PAUSED;
  wiim_meta_t meta = {0};
  char key[400];
  snprintf(key, sizeof(key), "%s|%s", st.title, st.artist);
  bool changed = strcmp(key, wiim.key) != 0;
  if (playing && (changed || !st.title[0])) {
    // Metadata has proper UTF-8 strings and the art URL; Spotify only fills it.
    char *mb = wiim_get(host, "getMetaInfo", &n);
    if (mb) {
      wiim_parse_meta(mb, n, &meta);
      free(mb);
    }
    if (meta.title[0]) {
      copy(st.title, sizeof(st.title), meta.title);
      if (meta.artist[0])
        copy(st.artist, sizeof(st.artist), meta.artist);
      if (meta.album[0])
        copy(st.album, sizeof(st.album), meta.album);
      snprintf(key, sizeof(key), "%s|%s", st.title, st.artist);
      changed = strcmp(key, wiim.key) != 0;
    }
  }
  if (!playing || !st.title[0]) {
    if (wiim.active)
      ESP_LOGI(TAG, "WiiM: no track (state %d, mode %d); microphone recognition resumes",
               st.state, st.mode);
    wiim.active = false;
    wiim.key[0] = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    anchor_frozen = false;
    xSemaphoreGive(lock);
    return false;
  }
  // Position at the moment the streamer answered: half the round trip.
  int64_t at = sent + (received - sent) / 2;
  if (changed || !wiim.active) {
    copy(wiim.key, sizeof(wiim.key), key);
    match_t *m = calloc(1, sizeof(*m));
    if (!m)
      return wiim.active;
    copy(m->track.title, sizeof(m->track.title), st.title);
    copy(m->track.artist, sizeof(m->track.artist), st.artist);
    copy(m->track.album, sizeof(m->track.album), st.album);
    m->track.has_track = true;
    m->track.duration_ms = st.length_ms;
    m->position_ms = st.position_ms;
    m->start_us = at;
    m->exact = true;
    if (strncmp(meta.art_url, "https://", 8) == 0)
      copy(m->artwork, sizeof(m->artwork), meta.art_url);
    else
      itunes_art(st.title, st.artist, m->fallback_art, sizeof(m->fallback_art));
    ESP_LOGI(TAG, "WiiM track: mode=%d length=%d ms pos=%d ms art=%s",
             st.mode, st.length_ms, st.position_ms,
             m->artwork[0] ? "streamer" : m->fallback_art[0] ? "itunes" : "none");
    wiim.active = true;
    // Alternative spellings belong to the last AudD/Shazam match, not this track.
    memset(alt_title, 0, sizeof(alt_title));
    memset(alt_artist, 0, sizeof(alt_artist));
    apply_match(m, false);
    free(m);
    return true;
  }
  // Same track: follow seeks, pauses and clock drift.
  xSemaphoreTake(lock, portMAX_DELAY);
  bool frozen = st.state == WIIM_PAUSED;
  int64_t predicted = anchor_position_ms + (anchor_frozen ? 0 : (at - anchor_us) / 1000);
  if (frozen || anchor_frozen != frozen || llabs(predicted - st.position_ms) > 400) {
    anchor_position_ms = st.position_ms;
    anchor_us = at;
  }
  anchor_frozen = frozen;
  anchor_exact = true;
  if (st.length_ms > 0)
    state.duration_ms = st.length_ms;
  xSemaphoreGive(lock);
  return true;
}

// Provider order: Shazam when a RapidAPI key is stored and not paused; AudD as
// fallback only when an AudD token exists (AudD is paid per request).
static request_result_t request(const app_config_t *cfg, bool waiting_next) {
  const char *why;
  bool use_shazam = shazam_usable(&why);
  if (!use_shazam && !cfg->audd_token[0]) {
    status(*why ? why : "설정에서 RapidAPI 키 또는 AudD 토큰을 넣어 주세요",
           false);
    return REQUEST_AUTH_ERROR;
  }
  stage(1);
  uint32_t rate = audio_in_sample_rate();
  size_t samples = (size_t)rate * 8;
  int16_t *pcm = heap_caps_malloc(samples * sizeof(*pcm), MALLOC_CAP_SPIRAM);
  match_t *m = heap_caps_calloc(1, sizeof(*m), MALLOC_CAP_SPIRAM);
  uint64_t index;
  int64_t start = esp_timer_get_time() - 8000000;
  if (!pcm || !m || !audio_in_copy_latest(pcm, samples, &index)) {
    free(pcm);
    free(m);
    status("녹음 버퍼를 준비하고 있어요", false);
    return REQUEST_NOT_READY;
  }
  status("곡을 인식하는 중…", true);
  float gain = pcm_prepare_recognition(pcm, samples);
  ESP_LOGI(TAG, "Recognition clip normalized, gain=%.2f, provider=%s", gain,
           use_shazam ? "shazam" : "audd");
  request_result_t result =
      use_shazam ? shazam_request(pcm, samples, rate, start, m)
                 : audd_request(cfg, pcm, samples, rate, start, m);
  if (result == REQUEST_SHAZAM_UNAVAILABLE) {
    if (cfg->audd_token[0]) {
      ESP_LOGW(TAG, "Falling back to AudD for this request");
      status("Shazam을 쓸 수 없어 AudD로 인식 중…", true);
      memset(m, 0, sizeof(*m));
      result = audd_request(cfg, pcm, samples, rate, start, m);
    } else {
      status(shazam_blocked_status, false);
      result = REQUEST_AUTH_ERROR;
    }
  }
  free(pcm);
  if (result == REQUEST_MATCHED)
    result = apply_match(m, waiting_next);
  free(m);
  return result;
}
static atomic_bool screenshot_requested;
bool music_service_take_screenshot_request(void) {
  return atomic_exchange(&screenshot_requested, false);
}
static bool control(const char *command) {
  if (strcmp(command, "SCREENSHOT") == 0) {
    // The UI task captures the screen on its next frame (LVGL lock held there).
    atomic_store(&screenshot_requested, true);
    return true;
  }
  if (strcmp(command, "FLASH_TEST") == 0) {
    esp_err_t err = app_settings_flash_test();
    ESP_LOGI(TAG, "FLASH_TEST result=%s", esp_err_to_name(err));
    return err == ESP_OK;
  }
  if (strcmp(command, "CALENDAR_REFRESH") == 0) {
    calendar_service_refresh(); // result is logged as "CALENDAR fetch ..."
    return true;
  }
  if (strcmp(command, "CRASH_CLEAR") == 0)
    return app_settings_clear_crash() == ESP_OK;
  if (strcmp(command, "RECOGNIZE") == 0) {
    music_service_recognize();
    return true;
  }
  if (strcmp(command, "DIAG") != 0)
    return false;
  unsigned now = (unsigned)(esp_timer_get_time() / 1000);
  if (xSemaphoreTake(lock, pdMS_TO_TICKS(250)) != pdTRUE) {
    ESP_LOGE(TAG, "SERVICE_DIAG state mutex timeout");
    return true;
  }
  bool busy = state.busy, has_track = state.has_track;
  ESP_LOGI(TAG, "SERVICE_TRACK title=%s artist=%s duration=%d lyrics=%d art=%d status=%s",
           state.title, state.artist, state.duration_ms, current != NULL,
           art_ready, state.status);
  int end = track_end_ms;
  int64_t raw_pos = anchor_position_ms + (anchor_frozen ? 0 : (esp_timer_get_time() - anchor_us) / 1000);
  bool exact = anchor_exact;
  int first_line = current && current->count ? (int)current->lines[0].time_ms : -1;
  int line_count = current ? (int)current->count : 0;
  xSemaphoreGive(lock);
  ESP_LOGI(TAG, "SERVICE_POS raw=%lld exact=%d wiim_delay=%d lines=%d first_line_ms=%d",
           (long long)raw_pos, exact, app_settings_get_wiim_delay(), line_count, first_line);
  unsigned stage_stamp = atomic_load(&stage_ms);
  unsigned loop_stamp = atomic_load(&loop_ms);
  // Sample the clock after the worker timestamps to avoid unsigned age underflow.
  now = (unsigned)(esp_timer_get_time() / 1000);
  ESP_LOGI(TAG,
           "SERVICE_DIAG stage=%d stage_age_ms=%u loop_age_ms=%u pending=%d "
           "wifi=%d time=%d busy=%d track=%d lyric_end=%d",
           atomic_load(&active_stage), now - stage_stamp,
           now - loop_stamp, atomic_load(&manual),
           music_net_connected(), music_net_time_ready(), busy, has_track, end);
  ESP_LOGI(TAG, "SERVICE_MEMORY reset_reason=%d internal=%u dma=%u dma_largest=%u psram=%u",
           (int)esp_reset_reason(),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  app_config_t cfg = app_settings_get();
  bool audd = cfg.audd_token[0] != 0;
  memset(&cfg, 0, sizeof(cfg));
  ESP_LOGI(TAG, "SERVICE_RECOG shazam_key=%d audd_token=%d shazam_month=%u "
           "shazam_boot=%u shazam_paused_s=%d",
           app_settings_has_rapidapi_key(), audd,
           music_net_time_ready()
               ? app_settings_shazam_usage(shazam_month(), false)
               : 0,
           atomic_load(&shazam_session_requests),
           shazam_blocked_until > esp_timer_get_time()
               ? (int)((shazam_blocked_until - esp_timer_get_time()) / 1000000)
               : 0);
  app_settings_log_crash_report();
  return true;
}
static void worker(void *unused) {
  (void)unused;
  jpeg_self_test();
  int64_t next = esp_timer_get_time() + 10000000, quiet_since = 0,
          handled_anchor = 0, next_track_try = 0;
  bool silent_armed = false, waiting_next = false;
  unsigned next_track_tries = 0;
  recog_retry_t retry = {0};
  for (;;) {
    atomic_store(&loop_ms, (unsigned)(esp_timer_get_time() / 1000));
    stage(0);
    app_config_t cfg = app_settings_get();
    int64_t now = esp_timer_get_time();
    float level = audio_in_status().level.rms_dbfs;
    if (atomic_exchange(&manual, false)) {
      recog_retry_begin(&retry, now / 1000);
      status("다시 인식 요청을 받았어요", true);
    }
    if (level < -55) {
      if (!quiet_since)
        quiet_since = now;
      if (now - quiet_since > 3000000)
        silent_armed = true;
    } else {
      quiet_since = 0;
      if (silent_armed) {
        next = now + 8000000;
        if (waiting_next)
          next_track_try = next;
        silent_armed = false;
      }
    }
    bool from_wiim = !cfg.demo && wiim_poll();
    wiim_source_active = from_wiim;
    if (from_wiim) {
      // The streamer reports the track: no microphone recognition needed.
      waiting_next = false;
      retry.active = false;
      if (music_net_connected() && music_net_time_ready())
        retry_artwork();
      memset(&cfg, 0, sizeof(cfg));
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    int end_ms = track_end_ms;
    int64_t epoch = anchor_us;
    int64_t position =
        anchor_position_ms + (now - anchor_us) / 1000 - cfg.lyric_delay_ms;
    bool ended = state.has_track && end_ms > 0 && position >= end_ms;
    xSemaphoreGive(lock);
    if (cfg.automatic && !cfg.demo && ended && epoch != handled_anchor) {
      handled_anchor = epoch;
      waiting_next = true;
      next_track_tries = 0;
      next_track_try = now;
      status("가사가 끝났어요 · 다음 곡 인식 중…", false);
      ESP_LOGI(TAG,
               "Lyrics ended: scheduling immediate next-track recognition");
    }
    if (retry.active && recog_retry_expired(&retry, now / 1000)) {
      retry.active = false;
      status("음악 또는 연결 준비가 필요해요 · 다시 눌러 주세요", false);
    }
    bool manual_due = recog_retry_due(&retry, now / 1000);
    bool due =
        cfg.automatic && (waiting_next ? now >= next_track_try : now >= next);
    if (!cfg.demo && (manual_due || due)) {
      const char *blocked = NULL;
      if (!cfg.audd_token[0] && !app_settings_has_rapidapi_key())
        blocked = "설정에서 RapidAPI 키 또는 AudD 토큰을 넣어 주세요";
      else if (!music_net_connected())
        blocked = "연결되면 인식을 다시 시도해요";
      else if (!music_net_time_ready())
        blocked = "보안 연결 시간을 맞추는 중…";
      else if (level < -55)
        blocked = "음악이 들리면 인식을 시작해요";
      if (blocked) {
        bool pending = retry.active && !recog_retry_expired(&retry, now / 1000);
        status(blocked, pending);
        if (!pending)
          retry.active = false;
      } else {
        ESP_LOGI(TAG, "Recognition attempt: %s, manual attempt %u",
                 waiting_next   ? "next-track"
                 : retry.active ? "manual"
                                : "periodic",
                 retry.attempts + 1);
        request_result_t result = request(&cfg, waiting_next);
        int64_t finished = esp_timer_get_time();
        // Shazam's free plan has 500 requests/month: stretch the periodic
        // re-check and the next-track retries while a RapidAPI key is set.
        bool quota = app_settings_has_rapidapi_key();
        int interval_s = cfg.interval_s;
        if (quota && interval_s < CONFIG_MUSIC_SERVICE_SHAZAM_MIN_INTERVAL_S)
          interval_s = CONFIG_MUSIC_SERVICE_SHAZAM_MIN_INTERVAL_S;
        next = finished + (int64_t)interval_s * 1000000;
        if (waiting_next)
          next_track_tries++;
        if (result == REQUEST_MATCHED) {
          waiting_next = false;
          recog_retry_finish(&retry, finished / 1000, true, false);
        } else if (result == REQUEST_NOT_READY) {
          status("녹음 버퍼를 준비하고 있어요", retry.active);
        } else {
          if (retry.active &&
              recog_retry_finish(&retry, finished / 1000, false,
                                 result == REQUEST_AUTH_ERROR)) {
            status("새 녹음으로 다시 듣는 중…", true);
            ESP_LOGI(TAG, "Manual retry queued with a fresh 8-second clip");
          }
          if (result == REQUEST_AUTH_ERROR)
            waiting_next = false;
          if (waiting_next && quota &&
              next_track_tries >=
                  CONFIG_MUSIC_SERVICE_SHAZAM_NEXT_TRACK_MAX_TRIES) {
            waiting_next = false; // periodic re-check takes over
            ESP_LOGI(TAG, "Next-track attempts exhausted; periodic re-check");
          }
          if (waiting_next)
            next_track_try =
                finished +
                (quota ? (int64_t)CONFIG_MUSIC_SERVICE_SHAZAM_NEXT_TRACK_RETRY_S *
                             1000000
                       : (result == REQUEST_TEMP_ERROR ? 15000000 : 8000000));
        }
      }
    }
    if (!atomic_load(&manual) && music_net_connected() && music_net_time_ready())
      retry_artwork();
    memset(&cfg, 0, sizeof(cfg));
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}
void music_service_start(void) {
  lock = xSemaphoreCreateMutex();
  art_queue = xQueueCreate(1, sizeof(music_art_t));
  if (!lock || !art_queue) {
    ESP_LOGE(TAG, "Unable to allocate service state");
    return;
  }
  app_settings_register_control(control);
  // Reserve decoder descriptors before fonts/network fragment scarce internal DMA RAM.
  jpeg_decode_engine_cfg_t jpeg_config = {.timeout_ms = 2000};
  esp_err_t jpeg_err = jpeg_new_decoder_engine(&jpeg_config, &jpeg_engine);
  if (jpeg_err != ESP_OK)
    ESP_LOGE(TAG, "JPEG engine initialization: %s", esp_err_to_name(jpeg_err));
  copy(state.status, sizeof(state.status), "음악을 듣는 중…");
  anchor_us = esp_timer_get_time();
  xTaskCreatePinnedToCore(worker, "recog_task", 24576, NULL, 2, NULL, 0);
}
