#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
typedef struct {
    uint32_t version;
    int screen, style, analog_theme, digital_theme, vu_ref, lyric_delay_ms, interval_s, brightness;
    bool automatic, demo;
    char wifi_ssid[33], wifi_password[65], audd_token[256];
} app_config_t;
esp_err_t app_settings_init(void);
app_config_t app_settings_get(void);
esp_err_t app_settings_set(const app_config_t *config);
void app_settings_start_provisioning(void);
// Exercises flash writes in a separate diagnostic namespace; never changes user settings.
esp_err_t app_settings_flash_test(void);

// Records this boot's reset reason in the "diag" namespace and logs the
// recent history plus any stored core dump summary (no secrets involved).
void app_settings_record_boot(void);
// Logs BOOT_HISTORY / CRASH lines again (used by CONTROL DIAG).
void app_settings_log_crash_report(void);
// Erases the stored core dump after it has been collected.
esp_err_t app_settings_clear_crash(void);
// Private Google Calendar iCal URL stored separately in NVS; empty if unset.
bool app_settings_get_ical_url(char *out, size_t cap);

typedef bool (*app_control_handler_t)(const char *command);
void app_settings_register_control(app_control_handler_t handler);
