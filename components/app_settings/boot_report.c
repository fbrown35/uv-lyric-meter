// Boot/reset history and core dump summary. Only public diagnostic data.
#include "app_settings.h"
#include "esp_core_dump.h"
#include "esp_log.h"
#include "esp_system.h"
#include "nvs.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "boot_report";
typedef struct {
  uint32_t boots;
  uint8_t last[8]; // newest first, esp_reset_reason_t values
} boot_history_t;
static boot_history_t history;

void app_settings_record_boot(void) {
  nvs_handle_t h;
  if (nvs_open("diag", NVS_READWRITE, &h) == ESP_OK) {
    size_t n = sizeof(history);
    if (nvs_get_blob(h, "boots", &history, &n) != ESP_OK || n != sizeof(history))
      memset(&history, 0, sizeof(history));
    memmove(history.last + 1, history.last, sizeof(history.last) - 1);
    history.last[0] = (uint8_t)esp_reset_reason();
    history.boots++;
    if (nvs_set_blob(h, "boots", &history, sizeof(history)) == ESP_OK)
      nvs_commit(h);
    nvs_close(h);
  }
  app_settings_log_crash_report();
}

void app_settings_log_crash_report(void) {
  char list[40] = "";
  for (int i = 0, p = 0; i < 8 && history.last[i]; i++)
    p += snprintf(list + p, sizeof(list) - p, "%s%u", i ? "," : "",
                  history.last[i]);
  ESP_LOGI(TAG, "BOOT_HISTORY boots=%" PRIu32 " recent=%s (newest first)",
           history.boots, list);
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
  if (esp_core_dump_image_check() != ESP_OK) {
    ESP_LOGI(TAG, "CRASH none stored");
    return;
  }
  static esp_core_dump_summary_t s; // ~1 KB, keep off the stack
  char reason[160] = "";
  esp_core_dump_get_panic_reason(reason, sizeof(reason));
  if (esp_core_dump_get_summary(&s) != ESP_OK) {
    ESP_LOGW(TAG, "CRASH stored but summary unreadable");
    return;
  }
  ESP_LOGW(TAG,
           "CRASH task=%s pc=0x%08" PRIx32 " mcause=0x%" PRIx32
           " mtval=0x%08" PRIx32 " ra=0x%08" PRIx32 " reason=%s",
           s.exc_task, s.exc_pc, s.ex_info.mcause, s.ex_info.mtval,
           s.ex_info.ra, reason);
#endif
}

esp_err_t app_settings_clear_crash(void) {
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
  esp_err_t err = esp_core_dump_image_erase();
  ESP_LOGI(TAG, "CRASH_CLEAR %s", esp_err_to_name(err));
  return err;
#else
  return ESP_ERR_NOT_SUPPORTED;
#endif
}
