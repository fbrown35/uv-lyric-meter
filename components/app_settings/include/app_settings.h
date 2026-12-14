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
// WiiM / LinkPlay streamer on the LAN (IP or hostname); empty if unset. Not a secret.
bool app_settings_get_wiim_host(char *out, size_t cap);
// Lyric delay for tracks reported by the WiiM (ms, positive = later). Stored in NVS
// music/wiim_delay; defaults to CONFIG_MUSIC_SERVICE_WIIM_DELAY_MS.
int app_settings_get_wiim_delay(void);
esp_err_t app_settings_set_wiim_delay(int ms);

// RapidAPI (Shazam) key, stored separately in NVS music/rapidapi_key. Never log it.
#define APP_RAPIDAPI_KEY_CAP 128
bool app_settings_has_rapidapi_key(void);
bool app_settings_get_rapidapi_key(char *out, size_t cap);
// Shazam requests counted for calendar month `yyyymm` (e.g. 202612); with
// add_one the counter is incremented first. Returns the (new) count.
unsigned app_settings_shazam_usage(int yyyymm, bool add_one);

typedef bool (*app_control_handler_t)(const char *command);
void app_settings_register_control(app_control_handler_t handler);
