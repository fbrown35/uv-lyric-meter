// Downloads the private Google Calendar iCal feed (URL kept only in NVS) and
// keeps today's events. Runs on demand so TLS memory is not used while music
// recognition is active.
#include "calendar_service.h"
#include "app_settings.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "music_net.h"
#include "sdkconfig.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "calendar";
static SemaphoreHandle_t lock;
static TaskHandle_t task;
static calendar_today_t latest;

void calendar_service_get(calendar_today_t *out) {
  memset(out, 0, sizeof(*out));
  if (lock && xSemaphoreTake(lock, pdMS_TO_TICKS(20)) == pdTRUE) {
    *out = latest;
    xSemaphoreGive(lock);
  }
}
void calendar_service_refresh(void) {
  if (task)
    xTaskNotifyGive(task);
}
static esp_err_t on_http(esp_http_client_event_t *e) {
  if (e->event_id == HTTP_EVENT_ON_DATA && e->data_len > 0 &&
      esp_http_client_get_status_code(e->client) == 200)
    ical_day_feed(e->user_data, e->data, (size_t)e->data_len);
  return ESP_OK;
}
// Local midnight (UTC epoch) and the UTC offset for today.
static void today(int64_t *day_start, int *offset) {
  time_t now = time(NULL);
  struct tm t;
  localtime_r(&now, &t);
  int64_t days = ical_days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
  t.tm_hour = t.tm_min = t.tm_sec = 0;
  t.tm_isdst = -1;
  *day_start = (int64_t)mktime(&t);
  *offset = (int)(days * 86400 - *day_start);
}
static bool fetch(const char *url) {
  ical_day_t *p = malloc(sizeof(*p)); // PSRAM-preferred default malloc
  if (!p)
    return false;
  int64_t day_start;
  int offset;
  today(&day_start, &offset);
  ical_day_init(p, day_start, offset);
  esp_http_client_config_t c = {.url = url,
                                .timeout_ms = 20000,
                                .crt_bundle_attach = esp_crt_bundle_attach,
                                .user_agent = "UVLyricMeter/0.2 (ESP32-P4)",
                                .event_handler = on_http,
                                .user_data = p,
                                .buffer_size = 4096,
                                .max_redirection_count = 3};
  esp_http_client_handle_t h = esp_http_client_init(&c);
  bool ok = false;
  if (h) {
    esp_err_t err = esp_http_client_perform(h);
    int status = esp_http_client_get_status_code(h);
    int64_t length = esp_http_client_get_content_length(h);
    esp_http_client_cleanup(h);
    ical_day_finish(p);
    // Never log the URL: it is a credential.
    ESP_LOGI(TAG, "CALENDAR fetch err=%s http=%d bytes=%lld today=%d%s",
             esp_err_to_name(err), status, (long long)length, p->count,
             p->truncated ? " (truncated)" : "");
    ok = err == ESP_OK && status == 200;
    if (ok && xSemaphoreTake(lock, portMAX_DELAY) == pdTRUE) {
      memcpy(latest.events, p->events, sizeof(latest.events));
      latest.count = p->count;
      latest.truncated = p->truncated;
      latest.day_start = day_start;
      latest.loaded = true;
      latest.generation++;
      xSemaphoreGive(lock);
    }
  }
  free(p);
  return ok;
}
static void worker(void *unused) {
  (void)unused;
  static char url[512];
  for (;;) {
    // Refresh only on request (the sleep screen asks on entry and every 15 min).
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    bool configured = app_settings_get_ical_url(url, sizeof(url));
    if (xSemaphoreTake(lock, portMAX_DELAY) == pdTRUE) {
      latest.configured = configured;
      xSemaphoreGive(lock);
    }
    if (!configured)
      continue;
    for (int i = 0; i < 60 && !(music_net_connected() && music_net_time_ready());
         i++)
      vTaskDelay(pdMS_TO_TICKS(1000));
    if (!fetch(url)) {
      vTaskDelay(pdMS_TO_TICKS(30000));
      fetch(url); // one retry; the UI keeps the previous list on failure
    }
    memset(url, 0, sizeof(url));
  }
}
void calendar_service_start(void) {
  setenv("TZ", CONFIG_MUSIC_DISPLAY_TIMEZONE, 1);
  tzset();
  lock = xSemaphoreCreateMutex();
  if (lock)
    xTaskCreate(worker, "calendar", 8192, NULL, 3, &task);
}
