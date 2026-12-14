#include <ctype.h>
#include "app_settings.h"
#include "cJSON.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include <stdatomic.h>
#include <string.h>

static app_config_t config;
esp_err_t app_settings_flash_test(void) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open("diag", NVS_READWRITE, &handle);
  if (err != ESP_OK) return err;
  uint8_t probe[1024];
  for (int i = 0; i < 12 && err == ESP_OK; i++) {
    memset(probe, i, sizeof(probe));
    err = nvs_set_blob(handle, "flash_probe", probe, sizeof(probe));
    if (err == ESP_OK) err = nvs_commit(handle);
    vTaskDelay(pdMS_TO_TICKS(40));
  }
  esp_err_t cleanup = nvs_erase_key(handle, "flash_probe");
  if (cleanup == ESP_OK) cleanup = nvs_commit(handle);
  nvs_close(handle);
  return err == ESP_OK ? cleanup : err;
}
static SemaphoreHandle_t mutex;
static atomic_int wiim_delay_ms = CONFIG_MUSIC_SERVICE_WIIM_DELAY_MS;
static atomic_bool rapidapi_key_set;
static _Atomic(app_control_handler_t) control_handler;
void app_settings_register_control(app_control_handler_t handler) {
  atomic_store(&control_handler, handler);
}
static bool valid(const app_config_t *c) {
  return c && c->version == 1 && c->screen >= 0 && c->screen < 4 &&
         // style: 0 analog, 1 LED spectrum, 2 cassette. analog_theme packs the
         // analog skin in bits 0-7 and the cassette skin in bits 8-15 so the
         // stored config_v1 blob layout (and Wi-Fi/token fields) stay unchanged.
         c->style >= 0 && c->style < 3 && c->analog_theme >= 0 &&
         (c->analog_theme & 0xFF) < 11 && (c->analog_theme >> 8) < 2 &&
         c->digital_theme >= 0 && c->digital_theme < 4 &&
         c->vu_ref >= -60 && c->vu_ref <= 0 && c->lyric_delay_ms >= -10000 &&
         c->lyric_delay_ms <= 10000 && c->interval_s >= 30 &&
         c->interval_s <= 600 && c->brightness >= 5 && c->brightness <= 100 &&
         memchr(c->wifi_ssid, 0, sizeof(c->wifi_ssid)) &&
         memchr(c->wifi_password, 0, sizeof(c->wifi_password)) &&
         memchr(c->audd_token, 0, sizeof(c->audd_token)) &&
         !strpbrk(c->audd_token, "\r\n");
}
esp_err_t app_settings_init(void) {
  mutex = xSemaphoreCreateMutex();
  if (!mutex)
    return ESP_ERR_NO_MEM;
  config = (app_config_t){.version = 1,
                          .style = 1,
                          .vu_ref = CONFIG_MUSIC_DISPLAY_VU_REF_DBFS,
                          .lyric_delay_ms = 6400,
                          .interval_s = 90,
                          .brightness = 80,
                          .automatic = true};
  esp_err_t err = nvs_flash_init();
  if (err != ESP_OK)
    return err;
  nvs_handle_t nvs;
  err = nvs_open("music", NVS_READWRITE, &nvs);
  if (err != ESP_OK)
    return err;
  app_config_t stored;
  size_t bytes = sizeof(stored);
  if (nvs_get_blob(nvs, "config_v1", &stored, &bytes) == ESP_OK &&
      bytes == sizeof(stored) && valid(&stored))
    config = stored;
  nvs_close(nvs);
  {
    int32_t d;
    nvs_handle_t h;
    if (nvs_open("music", NVS_READONLY, &h) == ESP_OK) {
      if (nvs_get_i32(h, "wiim_delay", &d) == ESP_OK && d >= -10000 && d <= 10000)
        atomic_store(&wiim_delay_ms, d);
      nvs_close(h);
    }
  }
  char key[APP_RAPIDAPI_KEY_CAP];
  atomic_store(&rapidapi_key_set, app_settings_get_rapidapi_key(key, sizeof(key)));
  memset(key, 0, sizeof(key));
  return ESP_OK;
}
app_config_t app_settings_get(void) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  app_config_t c = config;
  xSemaphoreGive(mutex);
  return c;
}
esp_err_t app_settings_set(const app_config_t *c) {
  if (!valid(c))
    return ESP_ERR_INVALID_ARG;
  xSemaphoreTake(mutex, portMAX_DELAY);
  nvs_handle_t nvs;
  esp_err_t err = nvs_open("music", NVS_READWRITE, &nvs);
  if (err == ESP_OK) {
    err = nvs_set_blob(nvs, "config_v1", c, sizeof(*c));
    if (err == ESP_OK)
      err = nvs_commit(nvs);
    nvs_close(nvs);
  }
  if (err == ESP_OK)
    config = *c;
  xSemaphoreGive(mutex);
  return err;
}
static bool string_field(cJSON *j, const char *key, char *out, size_t cap) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
  if (!cJSON_IsString(v) || strlen(v->valuestring) >= cap)
    return false;
  strcpy(out, v->valuestring);
  return true;
}
static bool public_options(cJSON *j, app_config_t *c) {
  if (!cJSON_IsObject(j) || !cJSON_GetArraySize(j))
    return false;
  struct {
    const char *name;
    int *value;
  } fields[] = {{"lyric_delay_ms", &c->lyric_delay_ms},
                {"vu_ref", &c->vu_ref},
                {"screen", &c->screen},
                {"style", &c->style},
                {"analog_theme", &c->analog_theme},
                {"digital_theme", &c->digital_theme},
                {"brightness", &c->brightness},
                {"interval_s", &c->interval_s}};
  cJSON *v;
  cJSON_ArrayForEach(v, j) {
    bool found = false;
    for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
      if (strcmp(v->string, fields[i].name) == 0 && cJSON_IsNumber(v) &&
          v->valuedouble == v->valueint) {
        *fields[i].value = v->valueint;
        found = true;
        break;
      }
    }
    if (!found && strcmp(v->string, "automatic") == 0 && cJSON_IsBool(v)) {
      c->automatic = cJSON_IsTrue(v);
      found = true;
    }
    if (!found && strcmp(v->string, "demo") == 0 && cJSON_IsBool(v)) {
      c->demo = cJSON_IsTrue(v);
      found = true;
    }
    if (!found)
      return false;
  }
  return true;
}
bool app_settings_get_ical_url(char *out, size_t cap) {
  nvs_handle_t nvs;
  size_t n = cap;
  out[0] = 0;
  if (nvs_open("music", NVS_READONLY, &nvs) != ESP_OK)
    return false;
  esp_err_t err = nvs_get_str(nvs, "ical_url", out, &n);
  nvs_close(nvs);
  if (err != ESP_OK)
    out[0] = 0;
  return err == ESP_OK && strncmp(out, "https://", 8) == 0;
}
int app_settings_get_wiim_delay(void) { return atomic_load(&wiim_delay_ms); }
esp_err_t app_settings_set_wiim_delay(int ms) {
  if (ms < -10000 || ms > 10000)
    return ESP_ERR_INVALID_ARG;
  nvs_handle_t nvs;
  esp_err_t err = nvs_open("music", NVS_READWRITE, &nvs);
  if (err == ESP_OK) {
    err = nvs_set_i32(nvs, "wiim_delay", ms);
    if (err == ESP_OK)
      err = nvs_commit(nvs);
    nvs_close(nvs);
  }
  if (err == ESP_OK)
    atomic_store(&wiim_delay_ms, ms);
  return err;
}
bool app_settings_get_wiim_host(char *out, size_t cap) {
  nvs_handle_t nvs;
  size_t n = cap;
  out[0] = 0;
  if (nvs_open("music", NVS_READONLY, &nvs) != ESP_OK)
    return false;
  esp_err_t err = nvs_get_str(nvs, "wiim_host", out, &n);
  nvs_close(nvs);
  if (err != ESP_OK)
    out[0] = 0;
  return err == ESP_OK && out[0];
}
// Host names / IPv4 only: letters, digits, '.', '-'.
static bool store_wiim_host(const char *host) {
  size_t len = strlen(host);
  if (len >= 64)
    return false;
  for (const char *p = host; *p; p++)
    if (!(isalnum((unsigned char)*p) || *p == '.' || *p == '-'))
      return false;
  nvs_handle_t nvs;
  if (nvs_open("music", NVS_READWRITE, &nvs) != ESP_OK)
    return false;
  esp_err_t err = len ? nvs_set_str(nvs, "wiim_host", host)
                      : nvs_erase_key(nvs, "wiim_host");
  if (err == ESP_ERR_NVS_NOT_FOUND)
    err = ESP_OK;
  if (err == ESP_OK)
    err = nvs_commit(nvs);
  nvs_close(nvs);
  return err == ESP_OK;
}
bool app_settings_has_rapidapi_key(void) { return atomic_load(&rapidapi_key_set); }
// RapidAPI keys are short printable ASCII tokens without spaces.
static bool rapidapi_key_valid(const char *key) {
  size_t len = strlen(key);
  if (len < 16 || len >= APP_RAPIDAPI_KEY_CAP)
    return false;
  for (const char *p = key; *p; p++)
    if (*p <= ' ' || *p > '~')
      return false;
  return true;
}
bool app_settings_get_rapidapi_key(char *out, size_t cap) {
  nvs_handle_t nvs;
  size_t n = cap;
  out[0] = 0;
  if (nvs_open("music", NVS_READONLY, &nvs) != ESP_OK)
    return false;
  esp_err_t err = nvs_get_str(nvs, "rapidapi_key", out, &n);
  nvs_close(nvs);
  if (err != ESP_OK || !rapidapi_key_valid(out)) {
    memset(out, 0, cap);
    return false;
  }
  return true;
}
// Stores (or with an empty string, removes) the RapidAPI Shazam key. Kept out
// of the config_v1 blob so the stored settings layout does not change.
static bool store_rapidapi_key(const char *key) {
  size_t len = strlen(key);
  if (len && !rapidapi_key_valid(key))
    return false;
  nvs_handle_t nvs;
  if (nvs_open("music", NVS_READWRITE, &nvs) != ESP_OK)
    return false;
  esp_err_t err = len ? nvs_set_str(nvs, "rapidapi_key", key)
                      : nvs_erase_key(nvs, "rapidapi_key");
  if (err == ESP_ERR_NVS_NOT_FOUND)
    err = ESP_OK;
  if (err == ESP_OK)
    err = nvs_commit(nvs);
  nvs_close(nvs);
  if (err == ESP_OK)
    atomic_store(&rapidapi_key_set, len != 0);
  return err == ESP_OK;
}
// Shazam request counter per calendar month in its own namespace (no secrets).
unsigned app_settings_shazam_usage(int yyyymm, bool add_one) {
  nvs_handle_t nvs;
  if (nvs_open("quota", add_one ? NVS_READWRITE : NVS_READONLY, &nvs) != ESP_OK)
    return add_one ? 1 : 0;
  int32_t month = 0;
  uint32_t count = 0;
  if (nvs_get_i32(nvs, "shz_month", &month) != ESP_OK || month != yyyymm ||
      nvs_get_u32(nvs, "shz_count", &count) != ESP_OK)
    count = 0;
  if (add_one) {
    count++;
    if (nvs_set_i32(nvs, "shz_month", yyyymm) == ESP_OK &&
        nvs_set_u32(nvs, "shz_count", count) == ESP_OK)
      nvs_commit(nvs);
  }
  nvs_close(nvs);
  return count;
}
// Stores (or with an empty string, removes) the private calendar URL.
static bool store_ical_url(const char *url) {
  size_t len = strlen(url);
  if (len && (len >= 512 || strncmp(url, "https://", 8) != 0 ||
              strpbrk(url, " \r\n\t")))
    return false;
  nvs_handle_t nvs;
  if (nvs_open("music", NVS_READWRITE, &nvs) != ESP_OK)
    return false;
  esp_err_t err = len ? nvs_set_str(nvs, "ical_url", url)
                      : nvs_erase_key(nvs, "ical_url");
  if (err == ESP_ERR_NVS_NOT_FOUND)
    err = ESP_OK;
  if (err == ESP_OK)
    err = nvs_commit(nvs);
  nvs_close(nvs);
  return err == ESP_OK;
}
static void provision(void *unused) {
  (void)unused;
  char line[1600];
  size_t used = 0;
  bool overflow = false;
  for (;;) {
    char ch;
    int n = usb_serial_jtag_read_bytes(&ch, 1, pdMS_TO_TICKS(100));
    if (n <= 0)
      continue;
    if (ch == '\r')
      continue;
    if (ch != '\n') {
      if (used + 1 < sizeof(line))
        line[used++] = ch;
      else
        overflow = true;
      continue;
    }
    line[used] = 0;
    if (!overflow && strncmp(line, "PROVISION ", 10) == 0) {
      cJSON *j = cJSON_Parse(line + 10);
      app_config_t c = app_settings_get();
      bool ok =
          j && string_field(j, "wifi_ssid", c.wifi_ssid, sizeof(c.wifi_ssid)) &&
          string_field(j, "wifi_password", c.wifi_password,
                       sizeof(c.wifi_password)) &&
          string_field(j, "audd_token", c.audd_token, sizeof(c.audd_token));
      // Optional: present -> store (empty string removes), absent -> unchanged.
      cJSON *key = cJSON_GetObjectItemCaseSensitive(j, "rapidapi_key");
      if (ok && key)
        ok = cJSON_IsString(key) && store_rapidapi_key(key->valuestring);
      if (ok)
        ok = app_settings_set(&c) == ESP_OK;
      cJSON_Delete(j);
      memset(&c, 0, sizeof(c));
      // Never log received lines or credentials. The host waits for this fixed
      // acknowledgement.
      ESP_LOGI("provision", "%s", ok ? "PROVISION_OK" : "PROVISION_FAILED");
    }
    if (!overflow && strncmp(line, "CALENDAR ", 9) == 0) {
      cJSON *j = cJSON_Parse(line + 9);
      cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "ical_url");
      bool ok = cJSON_IsString(v) && store_ical_url(v->valuestring);
      cJSON_Delete(j);
      // Never log the URL; it grants read access to the calendar.
      ESP_LOGI("provision", "%s", ok ? "CALENDAR_OK" : "CALENDAR_FAILED");
    }
    if (!overflow && strncmp(line, "WIIM ", 5) == 0) {
      cJSON *j = cJSON_Parse(line + 5);
      cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "host");
      cJSON *dly = cJSON_GetObjectItemCaseSensitive(j, "delay_ms");
      bool ok = (v || dly) && (!v || (cJSON_IsString(v) && store_wiim_host(v->valuestring))) &&
                (!dly || (cJSON_IsNumber(dly) && app_settings_set_wiim_delay(dly->valueint) == ESP_OK));
      cJSON_Delete(j);
      char host[64];
      app_settings_get_wiim_host(host, sizeof(host));
      ESP_LOGI("provision", "%s host=%s delay_ms=%d", ok ? "WIIM_OK" : "WIIM_FAILED",
               host[0] ? host : "(none)", app_settings_get_wiim_delay());
    }
    if (!overflow && strncmp(line, "SETTINGS ", 9) == 0) {
      cJSON *j = cJSON_Parse(line + 9);
      app_config_t c = app_settings_get();
      bool ok = public_options(j, &c) && app_settings_set(&c) == ESP_OK;
      cJSON_Delete(j);
      memset(&c, 0, sizeof(c));
      ESP_LOGI("settings", "%s", ok ? "SETTINGS_OK" : "SETTINGS_FAILED");
    }
    if (!overflow && strncmp(line, "CONTROL ", 8) == 0) {
      app_control_handler_t handler = atomic_load(&control_handler);
      bool accepted = handler && handler(line + 8);
      ESP_LOGI("control", "%s", accepted ? "CONTROL_OK" : "CONTROL_FAILED");
    }
    if (!overflow && strcmp(line, "GET_SETTINGS") == 0) {
      app_config_t c = app_settings_get();
      ESP_LOGI("settings",
               "SETTINGS_STATE screen=%d style=%d delay_ms=%d vu_ref=%d "
               "demo=%d automatic=%d",
               c.screen, c.style, c.lyric_delay_ms, c.vu_ref, c.demo,
               c.automatic);
      memset(&c, 0, sizeof(c));
    }
    memset(line, 0, sizeof(line));
    used = 0;
    overflow = false;
  }
}
void app_settings_start_provisioning(void) {
  if (!usb_serial_jtag_is_driver_installed()) {
    usb_serial_jtag_driver_config_t c = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    c.rx_buffer_size = 2048;
    esp_err_t err = usb_serial_jtag_driver_install(&c);
    if (err != ESP_OK) {
      ESP_LOGE("provision", "USB RX init: %s", esp_err_to_name(err));
      return;
    }
  }
  xTaskCreate(provision, "provision", 6144, NULL, 2, NULL);
}
