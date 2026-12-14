#include "music_ui.h"
#include "analog_meter.h"
#include "app_settings.h"
#include "audio_in.h"
#include "board.h"
#include "cassette.h"
#include "spectrum_meter.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "music_service.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "ui_font.h"
#include "vu_motion.h"
#include "vinyl.h"
#include "calendar_service.h"
#include "silence_timer.h"
#include "sdkconfig.h"
#include <stdio.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static lv_obj_t *root, *status_label, *title_label, *artist_label, *album_label,
    *lyrics_labels[7], *art_image;
static lv_obj_t *credential_fields[3], *keyboard;
static lv_obj_t *recognize_button, *art_tile, *hit_area, *chrome[32];
static unsigned chrome_count;
static bool idle_hidden, fading_out, wake_gesture;
static int64_t last_activity, fade_deadline, ignore_actions_until;
#define SLEEP_AFTER_US ((int64_t)CONFIG_MUSIC_DISPLAY_SLEEP_AFTER_S * 1000000)
static bool sleeping;
static silence_timer_t sleep_silence; // ignores brief noises, unlike the LP timer
static int64_t sleep_snooze_until, sleep_refresh_at, sleep_clock_at;
static void chrome_opacity(void *object, int32_t value) {
  lv_obj_set_style_opa(object, value, 0);
}
static void animate_chrome(lv_obj_t *object, int end, int duration) {
  lv_anim_delete(object, chrome_opacity);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, object);
  lv_anim_set_values(&a, lv_obj_get_style_opa(object, LV_PART_MAIN), end);
  lv_anim_set_duration(&a, duration);
  lv_anim_set_exec_cb(&a, chrome_opacity);
  lv_anim_start(&a);
}
static void wake_chrome(void) {
  if (!idle_hidden)
    return;
  idle_hidden = false;
  fading_out = false;
  wake_gesture = true;
  ignore_actions_until = esp_timer_get_time() + 150000;
  for (unsigned i = 0; i < chrome_count; i++) {
    lv_obj_clear_flag(chrome[i], LV_OBJ_FLAG_HIDDEN);
    animate_chrome(chrome[i], 255, 200);
  }
  ESP_LOGI("music_ui", "Auxiliary controls restored");
}
static void activity(lv_event_t *event) {
  lv_event_code_t code = lv_event_get_code(event);
  if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING ||
      code == LV_EVENT_RELEASED) {
    last_activity = esp_timer_get_time();
    if (code == LV_EVENT_PRESSED && sleeping) {
      // Touch wakes the music screen for another sleep period; the waking
      // touch itself must not trigger a button underneath.
      sleep_snooze_until = last_activity + SLEEP_AFTER_US;
      wake_gesture = true;
      ignore_actions_until = last_activity + 150000;
    }
    if (code == LV_EVENT_PRESSED)
      wake_chrome();
  }
}
static analog_meter_t *analog[2];
static spectrum_meter_t *spectrum;
static cassette_t *cassette;
static vu_motion_t needle;
static app_config_t cfg;
static bool rebuild;
static int settings_page;
static int64_t last_frame, report_time, last_text;
static unsigned rendered, updates;
static lv_point_t press_point;
static int previous_line = -999;
static music_art_t artwork;
static uint32_t displayed_track_id;
static lv_image_dsc_t artwork_descriptor;
static vinyl_t *default_record;
static bool audio_quiet;
static int64_t quiet_since;
static int64_t last_recognized_us;
static float track_progress = -1; // 0..1 when position and duration are known
// Auto meter: music is heard but there is no title, artwork or lyrics to show, so
// the meter screen is displayed without changing the saved screen choice.
static bool auto_meter, auto_suppressed;
static int64_t auto_since, music_silent_us = -1;
static uint32_t auto_track_id;
static int shown_screen(void) { return auto_meter && !settings_page ? 1 : cfg.screen; }
static const char *style_names[] = {"아날로그", "디지털", "카세트"};
// analog_theme packs the analog skin (bits 0-7) and cassette skin (bits 8-15);
// see app_settings valid().
static int analog_skin(void) { return cfg.analog_theme & 0xFF; }
static int cassette_skin(void) { return cfg.analog_theme >> 8; }
static const char *theme_name(void) {
  return cfg.style == 1   ? spectrum_meter_theme_name(cfg.digital_theme)
         : cfg.style == 2 ? cassette_theme_name(cassette_skin())
                          : analog_meter_theme_name(analog_skin());
}
// step: +1 next, -1 previous theme of the current style
static void cycle_theme(int step) {
  if (cfg.style == 1) {
    cfg.digital_theme =
        (cfg.digital_theme + step + SPECTRUM_METER_THEMES) % SPECTRUM_METER_THEMES;
  } else if (cfg.style == 2) {
    int c = (cassette_skin() + step + CASSETTE_THEMES) % CASSETTE_THEMES;
    cfg.analog_theme = analog_skin() | (c << 8);
  } else {
    int a = (analog_skin() + step + ANALOG_METER_THEMES) % ANALOG_METER_THEMES;
    cfg.analog_theme = a | (cassette_skin() << 8);
  }
}
static const char *screen_names[] = {"전체", "미터", "곡 정보", "가사 집중"};
static const char *TAG = "music_ui";

static lv_obj_t *label(lv_obj_t *parent, const char *text, int size, int x,
                       int y, int width) {
  lv_obj_t *o = lv_label_create(parent);
  lv_label_set_text(o, text);
  lv_obj_set_pos(o, x, y);
  if (width > 0)
    lv_obj_set_width(o, width);
  lv_obj_set_style_text_font(o, ui_font(size), 0);
  lv_obj_set_style_text_color(o, lv_color_hex(0xDEE8F2), 0);
  return o;
}
static void set_text(lv_obj_t *o, const char *text) {
  if (o && strcmp(lv_label_get_text(o), text) != 0)
    lv_label_set_text(o, text);
}
static void save(void) {
  app_config_t next = app_settings_get();
  next.screen = cfg.screen;
  next.style = cfg.style;
  next.analog_theme = cfg.analog_theme;
  next.digital_theme = cfg.digital_theme;
  next.vu_ref = cfg.vu_ref;
  next.lyric_delay_ms = cfg.lyric_delay_ms;
  next.interval_s = cfg.interval_s;
  next.brightness = cfg.brightness;
  next.automatic = cfg.automatic;
  next.demo = cfg.demo;
  esp_err_t err = app_settings_set(&next);
  if (err != ESP_OK)
    ESP_LOGE(TAG, "Settings save: %s", esp_err_to_name(err));
}
static void action(lv_event_t *e) {
  last_activity = esp_timer_get_time();
  int id = (int)(intptr_t)lv_event_get_user_data(e);
  switch (id) {
  case 1:
    cfg.style = (cfg.style + 1) % 3;
    break;
  case 2:
    cycle_theme(1);
    break;
  case 3:
    settings_page = 1;
    break;
  case 4:
    settings_page = 0;
    break;
  case 5:
    ESP_LOGI(TAG, "Recognition button click accepted");
    music_service_recognize();
    return;
  case 6:
    cfg.vu_ref = cfg.vu_ref > -60 ? cfg.vu_ref - 1 : -60;
    break;
  case 7:
    cfg.vu_ref = cfg.vu_ref < 0 ? cfg.vu_ref + 1 : 0;
    break;
  case 8:
  case 9: {
    // While the WiiM supplies the track its own delay is adjusted; the large
    // microphone-recognition delay stays untouched.
    int step = id == 8 ? -100 : 100;
    if (music_service_wiim_active()) {
      int d = app_settings_get_wiim_delay() + step;
      app_settings_set_wiim_delay(d < -10000 ? -10000 : d > 10000 ? 10000 : d);
      rebuild = true;
    } else {
      int d = cfg.lyric_delay_ms + step;
      cfg.lyric_delay_ms = d < -10000 ? -10000 : d > 10000 ? 10000 : d;
    }
    break;
  }
  case 10:
    cfg.interval_s = cfg.interval_s > 30 ? cfg.interval_s - 30 : 30;
    break;
  case 11:
    cfg.interval_s = cfg.interval_s < 600 ? cfg.interval_s + 30 : 600;
    break;
  case 12:
    cfg.automatic = !cfg.automatic;
    break;
  case 13:
    cfg.brightness = cfg.brightness > 15 ? cfg.brightness - 10 : 5;
    board_backlight_set(cfg.brightness);
    break;
  case 14:
    cfg.brightness = cfg.brightness < 90 ? cfg.brightness + 10 : 100;
    board_backlight_set(cfg.brightness);
    break;
  case 15:
    cfg.demo = !cfg.demo;
    break;
  case 16:
    settings_page = 2;
    break;
  case 17: {
    app_config_t next = app_settings_get();
    const char *ssid = lv_textarea_get_text(credential_fields[0]),
               *password = lv_textarea_get_text(credential_fields[1]),
               *token = lv_textarea_get_text(credential_fields[2]);
    if (strlen(ssid) >= sizeof(next.wifi_ssid) ||
        strlen(password) >= sizeof(next.wifi_password) ||
        strlen(token) >= sizeof(next.audd_token))
      return;
    strcpy(next.wifi_ssid, ssid);
    strcpy(next.wifi_password, password);
    strcpy(next.audd_token, token);
    if (app_settings_set(&next) != ESP_OK)
      return;
    memset(&next, 0, sizeof(next));
    settings_page = 1;
    break;
  }
  default:
    if (id >= 100 && id < 104) {
      cfg.screen = id - 100;
      if (auto_meter) { auto_meter = false; auto_suppressed = true; }
      settings_page = 0;
    } else
      return;
  }
  save();
  rebuild = true;
}
static lv_obj_t *button(const char *text, int x, int y, int w, int id) {
  lv_obj_t *o = lv_button_create(root);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, 52);
  lv_obj_set_style_bg_color(o, lv_color_hex(0x243B4E), 0);
  lv_obj_set_style_radius(o, 12, 0);
  lv_obj_t *l = label(o, text, 24, 0, 0, 0);
  lv_obj_center(l);
  lv_obj_add_event_cb(o, action, LV_EVENT_CLICKED, (void *)(intptr_t)id);
  return o;
}
static void touch(lv_event_t *e) {
  lv_indev_t *indev = lv_indev_active();
  if (!indev)
    return;
  lv_point_t p;
  lv_indev_get_point(indev, &p);
  lv_event_code_t code = lv_event_get_code(e);
  if (wake_gesture || esp_timer_get_time() < ignore_actions_until)
    return;
  bool meter_area = shown_screen() == 1 || (shown_screen() == 0 && p.y < 460);
  if (code == LV_EVENT_PRESSED)
    press_point = p;
  else if (code == LV_EVENT_DOUBLE_CLICKED && meter_area) {
    cfg.style = (cfg.style + 1) % 3;
    save();
    rebuild = true;
  } else if (code == LV_EVENT_LONG_PRESSED) {
    music_service_recognize();
  } else if (code == LV_EVENT_RELEASED) {
    int dx = p.x - press_point.x, dy = p.y - press_point.y;
    if (abs(dx) > 80 && abs(dx) > abs(dy)) {
      if (auto_meter) {
        // swiping away from the automatic meter: go to the neighbour of the
        // meter screen and stop switching until the next track
        cfg.screen = (1 + (dx < 0 ? 1 : 3)) % 4;
        auto_meter = false;
        auto_suppressed = true;
      } else {
        cfg.screen = (cfg.screen + (dx < 0 ? 1 : 3)) % 4;
      }
      save();
      rebuild = true;
    } else if (meter_area && abs(dy) > 70 && abs(dy) > abs(dx)) {
      cycle_theme(dy < 0 ? 1 : -1);
      save();
      rebuild = true;
    }
  }
}
static void focused(lv_event_t *e) {
  lv_keyboard_set_textarea(keyboard, lv_event_get_target_obj(e));
}
static void credentials(void) {
  label(root, "Wi-Fi · AudD 설정", 32, 32, 32, 800);
  button("돌아가기", 1060, 24, 180, 4);
  app_config_t c = app_settings_get();
  const char *names[] = {"Wi-Fi 이름", "Wi-Fi 비밀번호", "AudD API 토큰"};
  const char *values[] = {c.wifi_ssid, c.wifi_password, c.audd_token};
  for (int i = 0; i < 3; i++) {
    label(root, names[i], 24, 36, 110 + i * 100, 240);
    credential_fields[i] = lv_textarea_create(root);
    lv_obj_set_pos(credential_fields[i], 300, 100 + i * 100);
    lv_obj_set_size(credential_fields[i], 920, 74);
    lv_obj_set_style_text_font(credential_fields[i], ui_font(24), 0);
    lv_textarea_set_one_line(credential_fields[i], true);
    lv_textarea_set_max_length(credential_fields[i], i == 0   ? 32
                                                     : i == 1 ? 64
                                                              : 255);
    if (i)
      lv_textarea_set_password_mode(credential_fields[i], true);
    lv_textarea_set_text(credential_fields[i], values[i]);
    lv_obj_add_event_cb(credential_fields[i], focused, LV_EVENT_FOCUSED, NULL);
  }
  memset(&c, 0, sizeof(c));
  button("저장하고 연결", 900, 414, 320, 17);
  keyboard = lv_keyboard_create(root);
  lv_obj_set_size(keyboard, 1280, 300);
  lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(keyboard, credential_fields[0]);
}
static void settings(void) {
  char value[128];
  label(root, "설정", 32, 32, 32, 700);
  button("닫기", 1060, 24, 180, 4);
  snprintf(value, sizeof(value), "감도: %d dBFS = 0 VU", cfg.vu_ref);
  label(root, value, 24, 40, 132, 480);
  button("더 민감하게", 550, 116, 240, 6);
  button("덜 민감하게", 820, 116, 240, 7);
  if (music_service_wiim_active())
    snprintf(value, sizeof(value), "가사 지연(WiiM): %+.1f초",
             app_settings_get_wiim_delay() / 1000.0);
  else
    snprintf(value, sizeof(value), "가사 지연: %+.1f초",
             cfg.lyric_delay_ms / 1000.0);
  label(root, value, 24, 40, 224, 480);
  button("-0.1초", 550, 208, 240, 8);
  button("+0.1초", 820, 208, 240, 9);
  snprintf(value, sizeof(value), "자동 인식 간격: %d초", cfg.interval_s);
  label(root, value, 24, 40, 316, 480);
  button("-30초", 550, 300, 240, 10);
  button("+30초", 820, 300, 240, 11);
  snprintf(value, sizeof(value), "밝기: %d%%", cfg.brightness);
  label(root, value, 24, 40, 408, 480);
  button("어둡게", 550, 392, 240, 13);
  button("밝게", 820, 392, 240, 14);
  button(cfg.automatic ? "자동 인식: 켜짐" : "자동 인식: 꺼짐", 40, 506, 340,
         12);
  button(cfg.demo ? "미리보기: 켜짐" : "미리보기: 꺼짐", 410, 506, 340, 15);
  button("지금 곡 인식", 780, 506, 340, 5);
  button("Wi-Fi · AudD", 40, 604, 340, 16);
  label(root, "선택값은 재부팅 후에도 유지됩니다", 24, 410, 618, 800);
  label(root, "미리보기는 직접 작성한 시험 문구이며 실제 인식 결과가 아닙니다",
        24, 40, 710, 1180);
}
static void album(int x, int y, int size) {
  lv_obj_t *tile = lv_obj_create(root);
  art_tile = tile;
  lv_obj_set_pos(tile, x, y);
  lv_obj_set_size(tile, size, size);
  lv_obj_set_style_bg_color(tile, lv_color_hex(0x223C4B), 0);
  lv_obj_set_style_border_width(tile, 0, 0);
  lv_obj_set_style_pad_all(tile, 0, 0);
  lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
  if (artwork.pixels && !audio_quiet) {
    art_image = lv_image_create(tile);
    lv_image_set_src(art_image, &artwork_descriptor);
    int scale_x = size * 256 / artwork.width,
        scale_y = size * 256 / artwork.height;
    int scale = scale_x < scale_y ? scale_x : scale_y;
    lv_image_set_pivot(art_image, 0, 0);
    lv_image_set_scale(art_image, scale);
    lv_obj_set_pos(art_image, (size - artwork.width * scale / 256) / 2,
                   (size - artwork.height * scale / 256) / 2);
  } else {
    default_record = vinyl_create(tile, size);
    if (!default_record) {
      lv_obj_t *l = label(tile, "음악", 32, 0, 0, 0);
      lv_obj_center(l);
    }
    ESP_LOGI(TAG, "Album placeholder: rotating vinyl (%s)",
             audio_quiet ? "quiet input" : "no artwork");
  }
}
// Lyrics focus: box for the current line.
#define FOCUS_Y 150
#define FOCUS_W 1200
#define FOCUS_H 360
static char focus_text[512];
// Picks the largest font whose wrapped text fits the focus box, then centres the
// label vertically in it. Runs only when the line changes (fonts are cached).
static void fit_focus_line(lv_obj_t *l, const char *text) {
  static const int sizes[] = {120, 96, 80, 64, 48, 32};
  const lv_font_t *font = ui_font(32);
  lv_point_t size = {0, 0};
  for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
    const lv_font_t *f = ui_font(sizes[i]);
    lv_text_get_size(&size, text, f, 0, 0, FOCUS_W, LV_TEXT_FLAG_NONE);
    font = f;
    if (size.y <= FOCUS_H && size.x <= FOCUS_W)
      break;
  }
  lv_obj_set_style_text_font(l, font, 0);
  int y = FOCUS_Y + (FOCUS_H - size.y) / 2;
  lv_obj_set_y(l, y < FOCUS_Y ? FOCUS_Y : y);
}
static void lyric_label(int index, int x, int y, int width, int size) {
  lyrics_labels[index] = label(root, "", size, x, y, width);
  lv_label_set_long_mode(lyrics_labels[index], LV_LABEL_LONG_DOT);
  lv_obj_set_height(lyrics_labels[index], size >= 48   ? 120
                                          : size >= 32 ? 52
                                                       : 40);
  if (index != 3)
    lv_obj_set_style_text_color(lyrics_labels[index], lv_color_hex(0x7C91A3),
                                0);
}
// Calendar sleep screen: shown after CONFIG_MUSIC_DISPLAY_SLEEP_AFTER_S of
// silence, left again as soon as sound returns (or on touch).
static lv_obj_t *clock_label, *date_label, *agenda;
static uint32_t agenda_generation = UINT32_MAX;
static int agenda_state = -1;
static void sleep_clock(void) {
  time_t now = time(NULL);
  struct tm t;
  localtime_r(&now, &t);
  static const char *days[] = {"일", "월", "화", "수", "목", "금", "토"};
  char text[64];
  if (t.tm_year + 1900 < 2025) { // SNTP not ready yet
    set_text(clock_label, "--:--");
    set_text(date_label, "시간 동기화 중…");
    return;
  }
  snprintf(text, sizeof(text), "%02d:%02d", t.tm_hour, t.tm_min);
  set_text(clock_label, text);
  snprintf(text, sizeof(text), "%d월 %d일 %s요일", t.tm_mon + 1, t.tm_mday,
           days[t.tm_wday]);
  set_text(date_label, text);
}
static void sleep_agenda(void) {
  calendar_today_t cal;
  calendar_service_get(&cal);
  time_t now = time(NULL);
  bool stale = cal.loaded && (now < cal.day_start || now >= cal.day_start + 86400);
  int state = !cal.configured ? 0 : !cal.loaded ? 1 : stale ? 2 : 3;
  if (state == agenda_state && cal.generation == agenda_generation)
    return;
  agenda_state = state;
  agenda_generation = cal.generation;
  if (stale)
    calendar_service_refresh(); // the day changed while sleeping
  lv_obj_clean(agenda);
  lv_obj_t *head = label(agenda, "오늘 일정", 32, 0, 0, 640);
  lv_obj_set_style_text_color(head, lv_color_hex(0x8FA3B8), 0);
  if (state < 3 || cal.count == 0) {
    lv_obj_t *l = label(agenda,
                        state == 0   ? "캘린더가 설정되지 않았어요"
                        : state != 3 ? "일정을 불러오는 중…"
                                     : "오늘 남은 일정이 없어요",
                        24, 0, 60, 640);
    lv_obj_set_style_text_color(l, lv_color_hex(0x6F8296), 0);
    return;
  }
  int y = 60;
  for (int i = 0; i < cal.count && y < 600; i++, y += 56) {
    const ical_event_t *e = &cal.events[i];
    char when[32];
    if (e->all_day) {
      snprintf(when, sizeof(when), "종일");
    } else {
      time_t start = (time_t)e->start;
      struct tm t;
      localtime_r(&start, &t);
      if (e->start < cal.day_start)
        snprintf(when, sizeof(when), "어제부터");
      else
        snprintf(when, sizeof(when), "%02d:%02d", t.tm_hour, t.tm_min);
    }
    lv_obj_t *w = label(agenda, when, 24, 0, y, 130);
    lv_obj_set_style_text_color(w, lv_color_hex(0xE0B060), 0);
    lv_obj_t *s = label(agenda, e->summary[0] ? e->summary : "(제목 없음)", 24,
                        140, y, 500);
    lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
    lv_obj_set_height(s, 34);
  }
  if (cal.truncated || y >= 600)
    label(agenda, "…", 24, 140, y, 500);
}
static void build_sleep(void) {
  clock_label = label(root, "", 120, 80, 220, 520);
  date_label = label(root, "", 32, 80, 380, 520);
  lv_obj_set_style_text_color(date_label, lv_color_hex(0x8FA3B8), 0);
  agenda = lv_obj_create(root);
  lv_obj_remove_style_all(agenda);
  lv_obj_set_pos(agenda, 600, 110);
  lv_obj_set_size(agenda, 640, 640);
  lv_obj_clear_flag(agenda, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  agenda_state = -1;
  sleep_clock();
  sleep_agenda();
}
// Average colour of the current album art (RGB888), sampled on a coarse grid.
static uint32_t artwork_average(void) {
  if (!artwork.pixels)
    return 0;
  unsigned red = 0, green = 0, blue = 0, count = 0;
  const uint16_t *pixels = (const uint16_t *)artwork.pixels;
  size_t total = (size_t)artwork.width * artwork.height;
  size_t step = total / 64 ? total / 64 : 1;
  for (size_t i = 0; i < total; i += step) {
    uint16_t color =
        pixels[(i / artwork.width) * (artwork.stride / 2) + (i % artwork.width)];
    red += ((color >> 11) & 31) * 255 / 31;
    green += ((color >> 5) & 63) * 255 / 63;
    blue += (color & 31) * 255 / 31;
    count++;
  }
  return ((red / count) << 16) | ((green / count) << 8) | (blue / count);
}
static void build(void) {
  if (root)
    lv_obj_delete(root);
  default_record = NULL;
  memset(analog, 0, sizeof(analog));
  spectrum = NULL;
  cassette = NULL;
  memset(lyrics_labels, 0, sizeof(lyrics_labels));
  title_label = artist_label = album_label = status_label = art_image = NULL;
  previous_line = -999;
  chrome_count = 0;
  recognize_button = art_tile = hit_area = NULL;
  root = lv_obj_create(lv_screen_active());
  lv_obj_remove_style_all(root);
  lv_obj_set_style_text_font(root, ui_font(24), 0);
  lv_obj_set_size(root, 1280, 800);
  lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
  clock_label = date_label = agenda = NULL;
  if (sleeping) {
    build_sleep();
    return;
  }
  if (shown_screen() == 3 && !settings_page) {
    uint32_t base = 0x163344;
    if (artwork.pixels) {
      unsigned red = 0, green = 0, blue = 0, count = 0;
      const uint16_t *pixels = (const uint16_t *)artwork.pixels;
      size_t total = (size_t)artwork.width * artwork.height;
      size_t step = total / 64;
      if (!step)
        step = 1;
      for (size_t i = 0; i < total; i += step) {
        uint16_t color = pixels[(i / artwork.width) * (artwork.stride / 2) +
                                (i % artwork.width)];
        red += ((color >> 11) & 31) * 255 / 31;
        green += ((color >> 5) & 63) * 255 / 63;
        blue += (color & 31) * 255 / 31;
        count++;
      }
      base = ((red / count) << 16) | ((green / count) << 8) | (blue / count);
    }
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(
        root, lv_color_mix(lv_color_hex(base), lv_color_hex(0x0C121A), 70), 0);
    lv_obj_set_style_bg_grad_color(root, lv_color_hex(0x0C121A), 0);
    lv_obj_set_style_bg_grad_dir(root, LV_GRAD_DIR_VER, 0);
  }
  if (settings_page == 2) {
    credentials();
    return;
  }
  if (settings_page == 1) {
    settings();
    return;
  }
  label(root, auto_meter ? "미터 (자동)" : screen_names[cfg.screen], 32, 32, 25, 220);
  status_label = label(root, "연결 확인 중…", 24, 270, 33, 330);
  lv_label_set_long_mode(status_label, LV_LABEL_LONG_DOT);
  recognize_button = button("다시 인식", 620, 20, 170, 5);
  lv_obj_set_style_bg_color(recognize_button, lv_color_hex(0x24786E), 0);
  button(style_names[cfg.style], 810, 20, 140, 1);
  button(theme_name(), 970, 20, 140, 2);
  button("설정", 1130, 20, 118, 3);
  if (shown_screen() < 2) {
    // Meter area: y 100..470 on the full screen, 100..720 on the meter screen.
    int h = shown_screen() == 0 ? 365 : 620;
    if (cfg.style == 1) {
      spectrum = spectrum_meter_create(root, 1216, h, cfg.digital_theme);
      if (spectrum)
        lv_obj_set_pos(spectrum_meter_object(spectrum), 32, 102);
    } else if (cfg.style == 2) {
      cassette = cassette_create(root, 1216, h, cassette_skin());
      if (cassette) {
        lv_obj_set_pos(cassette_object(cassette), 32, 102);
        cassette_set_tint(cassette, artwork.pixels ? artwork_average() : 0);
      }
    } else if (analog_meter_is_single(analog_skin())) {
      analog[0] = analog_meter_create(root, 1216, h, "", analog_skin());
      if (analog[0])
        lv_obj_set_pos(analog_meter_object(analog[0]), 32, 102);
    } else {
      for (int i = 0; i < 2; i++) {
        analog[i] = analog_meter_create(root, 600, h, i ? "R" : "L", analog_skin());
        if (analog[i])
          lv_obj_set_pos(analog_meter_object(analog[i]), 32 + i * 616, 102);
      }
    }
  }
  if (shown_screen() == 0) {
    album(32, 482, 200);
    title_label = label(root, "음악을 듣는 중…", 32, 270, 482, 960);
    artist_label = label(root, "", 24, 270, 535, 960);
    lyric_label(3, 270, 592, 950, 32);
    lyric_label(4, 270, 650, 950, 24);
  } else if (shown_screen() == 2) {
    album(32, 120, 360);
    title_label = label(root, "음악을 듣는 중…", 32, 32, 505, 450);
    artist_label = label(root, "", 24, 32, 565, 450);
    album_label = label(root, "", 24, 32, 615, 450);
    for (int i = 0; i < 7; i++)
      lyric_label(i, 520, 130 + i * 76, 700, i == 3 ? 32 : 24);
  } else if (shown_screen() == 3) {
    // The current line gets the largest font that fits FOCUS_W x FOCUS_H
    // (chosen per line in fit_focus_line); neighbours stay small above/below.
    lyric_label(2, 60, FOCUS_Y - 62, 1160, 32);
    lyric_label(3, 40, FOCUS_Y, FOCUS_W, 48);
    lyric_label(4, 60, FOCUS_Y + FOCUS_H + 14, 1160, 32);
    for (int i = 2; i <= 4; i++)
      lv_obj_set_style_text_align(lyrics_labels[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(lyrics_labels[3], LV_LABEL_LONG_WRAP);
    lv_obj_set_height(lyrics_labels[3], LV_SIZE_CONTENT);
    focus_text[0] = 0;
    album(32, 590, 130);
    title_label = label(root, "음악을 듣는 중…", 24, 184, 640, 1050);
  }
  if (title_label)
    lv_label_set_long_mode(title_label, LV_LABEL_LONG_DOT);
  if (artist_label)
    lv_label_set_long_mode(artist_label, LV_LABEL_LONG_DOT);
  lv_obj_t *hit = lv_obj_create(root);
  hit_area = hit;
  lv_obj_remove_style_all(hit);
  lv_obj_set_pos(hit, 16, 100);
  lv_obj_set_size(hit, 1248, 610);
  lv_obj_clear_flag(hit, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(hit, touch, LV_EVENT_ALL, NULL);
  for (int i = 0; i < 4; i++)
    button(screen_names[i], 32 + i * 312, 734, 280, 100 + i);
  for (uint32_t n = 0; n < lv_obj_get_child_count(root); n++) {
    lv_obj_t *child = lv_obj_get_child(root, n);
    bool keep = child == title_label || child == art_tile || child == hit_area;
    for (int i = 0; i < 2; i++)
      if (analog[i] && child == analog_meter_object(analog[i]))
        keep = true;
    if ((spectrum && child == spectrum_meter_object(spectrum)) ||
        (cassette && child == cassette_object(cassette)))
      keep = true;
    for (int i = 0; i < 7; i++)
      if (child == lyrics_labels[i])
        keep = true;
    if (!keep && chrome_count < 32) {
      chrome[chrome_count++] = child;
      if (idle_hidden) {
        lv_obj_set_style_opa(child, 0, 0);
        lv_obj_add_flag(child, LV_OBJ_FLAG_HIDDEN);
      }
    }
  }
  ESP_LOGI(TAG, "screen=%d style=%d theme=%d", cfg.screen, cfg.style,
           cfg.style == 1 ? cfg.digital_theme : cfg.analog_theme);
}
static void translate_y(void *obj, int32_t y) {
  lv_obj_set_style_translate_y(obj, y, 0);
}
static void clear_artwork(void) {
  if (art_image)
    lv_image_set_src(art_image, NULL);
  if (artwork.pixels) {
    lv_image_cache_drop(&artwork_descriptor);
    free(artwork.pixels);
  }
  artwork = (music_art_t){0};
}
static void update_text(void) {
  music_snapshot_t snapshot;
  music_service_snapshot(&snapshot);
  if (snapshot.recognized_us != last_recognized_us) {
    last_recognized_us = snapshot.recognized_us;
    quiet_since = 0;
    if (audio_quiet && artwork.pixels && !settings_page) rebuild = true;
    audio_quiet = false;
  }
  if (snapshot.track_id != displayed_track_id) {
    displayed_track_id = snapshot.track_id;
    clear_artwork();
    if (!settings_page)
      rebuild = true;
  }
  if (settings_page)
    return;
  if (recognize_button) {
    lv_obj_clear_state(recognize_button, LV_STATE_DISABLED);
    set_text(lv_obj_get_child(recognize_button, 0),
             snapshot.request_pending ? "예약됨"
             : snapshot.busy          ? "다시 요청"
                                      : "다시 인식");
  }
  char status[160];
  snprintf(status, sizeof(status), "%s · %s",
           snapshot.connected ? "Wi-Fi 연결" : "오프라인", snapshot.status);
  set_text(status_label, status);
  set_text(title_label,
           snapshot.has_track ? snapshot.title : "음악을 듣는 중…");
  track_progress = snapshot.has_track && snapshot.duration_ms > 0
                       ? (float)snapshot.position_ms / snapshot.duration_ms
                       : -1;
  if (track_progress > 1)
    track_progress = 1;
  {
    bool lyrics = false;
    for (int i = 0; i < 7 && !lyrics; i++)
      lyrics = snapshot.lines[i][0] != 0;
    bool info = snapshot.has_track || artwork.pixels || lyrics;
    bool music = music_silent_us == 0; // silence timer: sustained sound
    int64_t now = esp_timer_get_time();
    if (snapshot.track_id != auto_track_id || !music) {
      auto_track_id = snapshot.track_id;
      auto_suppressed = false;
    }
    bool want = music && !info && !auto_suppressed && cfg.screen != 1 && !sleeping;
    if (!want) {
      auto_since = 0;
      if (auto_meter) {
        auto_meter = false;
        rebuild = true;
        ESP_LOGI(TAG, "Auto meter off: %s", info ? "track info arrived" : "no music");
      }
    } else if (!auto_meter) {
      if (!auto_since)
        auto_since = now;
      else if (now - auto_since >= 3000000) {
        auto_meter = true;
        rebuild = true;
        ESP_LOGI(TAG, "Auto meter on: music without title, artwork or lyrics");
      }
    }
  }
  if (cassette) {
    char line[400];
    snprintf(line, sizeof(line), "%s%s%s",
             snapshot.has_track ? snapshot.title : "음악을 듣는 중…",
             snapshot.artist[0] ? "  ·  " : "", snapshot.artist);
    char rate[24];
    snprintf(rate, sizeof(rate), "PCM %ukHz", (unsigned)(audio_in_sample_rate() / 1000));
    cassette_set_text(cassette, rate, line);
  }
  char artist[512];
  snprintf(artist, sizeof(artist), "%s%s%s", snapshot.artist,
           snapshot.album[0] ? " · " : "", snapshot.album);
  set_text(artist_label, artist);
  set_text(album_label, snapshot.release);
  for (int i = 0; i < 7; i++)
    if (lyrics_labels[i]) {
      const char *text = snapshot.lines[i];
      if (i == 3 && !*text) {
        if (snapshot.lyrics_ended)
          text = "가사가 끝났어요 · 다음 곡을 확인하는 중…";
        else if (snapshot.synced && snapshot.line_index >= 0)
          text = "연주 중…";
        else if (snapshot.busy)
          text = "음악을 확인하는 중…";
        else
          text = snapshot.has_track
                     ? (snapshot.synced ? "가사 시작을 기다리는 중…"
                                        : "가사 정보 없음")
                     : "음악을 듣는 중…";
      }
      if (i == 3 && shown_screen() == 3) {
        if (strcmp(focus_text, text) != 0) {
          strlcpy(focus_text, text, sizeof(focus_text));
          fit_focus_line(lyrics_labels[3], text);
        }
      }
      set_text(lyrics_labels[i], text);
    }
  if (snapshot.line_index != previous_line && shown_screen() == 3 &&
      lyrics_labels[3]) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, lyrics_labels[3]);
    lv_anim_set_values(&a, 18, 0);
    lv_anim_set_duration(&a, 240);
    lv_anim_set_exec_cb(&a, translate_y);
    lv_anim_start(&a);
  }
  previous_line = snapshot.line_index;
}
// Diagnostics: dumps the screen at 1/4 scale (320x200 RGB565) over the console
// as "SHOT <row> <hex>" lines; tools/screenshot.py turns it into a PNG.
static void dump_screenshot(void) {
  lv_draw_buf_t *shot = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_RGB565);
  if (!shot) {
    ESP_LOGE(TAG, "SHOT failed: no memory");
    return;
  }
  int w = shot->header.w, h = shot->header.h, stride = shot->header.stride;
  printf("SHOT_BEGIN %d %d\n", w / 4, h / 4);
  static char line[320 * 4 + 32];
  for (int y = 0; y < h; y += 4) {
    const uint16_t *row = (const uint16_t *)(shot->data + (size_t)y * stride);
    int n = snprintf(line, sizeof(line), "SHOT %d ", y / 4);
    for (int x = 0; x < w && n + 5 < (int)sizeof(line); x += 4)
      n += snprintf(line + n, sizeof(line) - n, "%04x", row[x]);
    printf("%s\n", line);
    if ((y & 31) == 0)
      vTaskDelay(1); // let the console drain and keep the watchdog fed
  }
  printf("SHOT_END\n");
  lv_draw_buf_destroy(shot);
}
static void frame(lv_timer_t *t) {
  (void)t;
  if (music_service_take_screenshot_request())
    dump_screenshot();
  if (rebuild) {
    rebuild = false;
    build();
    last_text = 0;
  }
  int64_t now = esp_timer_get_time();
  audio_in_status_t audio = audio_in_status();
  if (audio.block_count && audio.level.rms_dbfs < -55) {
    if (!quiet_since) quiet_since = now;
  } else {
    quiet_since = 0;
  }
  bool quiet = quiet_since && now - quiet_since >= 10000000;
  if (quiet != audio_quiet) {
    audio_quiet = quiet;
    if (artwork.pixels && !settings_page && shown_screen() != 1)
      rebuild = true;
  }
  int64_t silent_us = silence_timer_step(
      &sleep_silence, now,
      audio.block_count && audio.level.rms_dbfs >= -55);
  music_silent_us = silent_us;
  bool want_sleep = !settings_page && silent_us >= SLEEP_AFTER_US &&
                    now >= sleep_snooze_until;
  if (want_sleep != sleeping) {
    sleeping = want_sleep;
    rebuild = true;
    if (sleeping) {
      calendar_service_refresh();
      sleep_refresh_at = now + 15LL * 60 * 1000000;
      // Dim while nobody is listening; restored from settings on wake.
      board_backlight_set(cfg.brightness > 30 ? 30 : cfg.brightness);
    } else {
      board_backlight_set(cfg.brightness);
    }
    ESP_LOGI(TAG, "SLEEP %s", sleeping ? "enter: silence, calendar screen"
                                       : "exit: sound or touch");
  }
  if (sleeping && !rebuild) {
    if (now >= sleep_refresh_at) {
      sleep_refresh_at = now + 15LL * 60 * 1000000;
      calendar_service_refresh();
    }
    if (now >= sleep_clock_at) {
      sleep_clock_at = now + 1000000;
      sleep_clock();
      sleep_agenda();
    }
    return; // no meters, lyrics or artwork while sleeping
  }
  vinyl_update(default_record, now);
  float dt = (now - last_frame) / 1000000.0f;
  last_frame = now;
  if (wake_gesture && now >= ignore_actions_until) {
    bool pressed = false;
    for (lv_indev_t *input = lv_indev_get_next(NULL); input;
         input = lv_indev_get_next(input))
      if (lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED)
        pressed = true;
    if (!pressed)
      wake_gesture = false;
  }
  if (!settings_page && !idle_hidden && now - last_activity >= 10000000) {
    idle_hidden = true;
    fading_out = true;
    fade_deadline = now + 900000;
    for (unsigned i = 0; i < chrome_count; i++)
      animate_chrome(chrome[i], 0, 900);
    ESP_LOGI(TAG, "Idle fade: retaining meters, lyrics, title and album art");
  }
  if (fading_out && now >= fade_deadline) {
    for (unsigned i = 0; i < chrome_count; i++)
      lv_obj_add_flag(chrome[i], LV_OBJ_FLAG_HIDDEN);
    fading_out = false;
  }
  if (!settings_page && shown_screen() < 2) {
    audio_in_status_t st = audio;
    float amplitude = vu_motion_step(
        &needle, vu_motion_target(st.level.rms_dbfs, cfg.vu_ref), dt);
    if (spectrum) {
      // Single microphone: both L/R strips show the same level.
      float lr[2] = {st.level.rms_dbfs, st.level.rms_dbfs};
      spectrum_meter_update(spectrum, st.spectrum_db, lr, cfg.vu_ref, dt);
    } else if (cassette) {
      cassette_update(cassette, track_progress, st.level.rms_dbfs >= -55,
                      st.level.rms_dbfs, cfg.vu_ref, dt);
    } else {
      for (int i = 0; i < 2; i++)
        analog_meter_update(analog[i], amplitude, st.level.peak_dbfs >= -0.5f);
    }
  }
  if (now - last_text >= 100000) {
    last_text = now;
    app_config_t latest = app_settings_get();
    bool layout_changed = latest.screen != cfg.screen ||
                          latest.style != cfg.style ||
                          latest.analog_theme != cfg.analog_theme ||
                          latest.digital_theme != cfg.digital_theme;
    if (settings_page && (latest.lyric_delay_ms != cfg.lyric_delay_ms ||
                          latest.vu_ref != cfg.vu_ref))
      layout_changed = true;
    if (latest.brightness != cfg.brightness)
      board_backlight_set(latest.brightness);
    cfg = latest;
    if (layout_changed)
      rebuild = true;
    update_text();
    music_art_t incoming;
    if (music_service_take_art(&incoming)) {
      if (incoming.track_id != displayed_track_id) {
        free(incoming.pixels);
        return;
      }
      clear_artwork();
      artwork = incoming;
      // A newly downloaded cover takes precedence over an earlier quiet-input state.
      quiet_since = 0;
      audio_quiet = false;
      ESP_LOGI(TAG, "Album artwork received: replacing vinyl, track=%u",
               (unsigned)incoming.track_id);
      artwork_descriptor =
          (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC,
                                      .cf = LV_COLOR_FORMAT_RGB565,
                                      .w = artwork.width,
                                      .h = artwork.height,
                                      .stride = artwork.stride},
                           .data_size = artwork.stride * artwork.height,
                           .data = artwork.pixels};
      if (!settings_page)
        rebuild = true;
    }
  }
  updates++;
  if (now - report_time >= 5000000) {
    float seconds = (now - report_time) / 1000000.0f;
    ESP_LOGI(TAG, "render %.1f fps, updates %.1f Hz, silent %llds", rendered / seconds,
             updates / seconds, (long long)(silence_timer_step(&sleep_silence, now, false) / 1000000));
    if (spectrum) {
      audio_in_status_t st = audio_in_status();
      float mx = -999;
      for (int b = 0; b < SPECTRUM_BANDS; b++)
        if (st.spectrum_db[b] > mx) mx = st.spectrum_db[b];
      ESP_LOGI(TAG, "spectrum seq=%u max_band=%.1f dB rms=%.1f ref=%d lit=%d",
               (unsigned)st.spectrum_seq, mx, st.level.rms_dbfs, cfg.vu_ref,
               spectrum_meter_debug_lit(spectrum));
    }
    report_time = now;
    rendered = updates = 0;
  }
}
static void render_done(lv_event_t *e) {
  (void)e;
  rendered++;
}
void music_ui_start(lv_display_t *display) {
  ui_font_init();
  cfg = app_settings_get();
  lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0x0C121A), 0);
  lv_obj_set_style_pad_all(lv_screen_active(), 0, 0);
  lv_obj_clear_flag(lv_screen_active(), LV_OBJ_FLAG_SCROLLABLE);
  build();
  last_activity = esp_timer_get_time();
  silence_timer_init(&sleep_silence, 1000000.0f, 0.6f);
  for (lv_indev_t *input = lv_indev_get_next(NULL); input;
       input = lv_indev_get_next(input)) {
    if (lv_indev_get_display(input) == display)
      lv_indev_add_event_cb(input, activity, LV_EVENT_ALL, NULL);
  }
  last_frame = report_time = esp_timer_get_time();
  lv_display_add_event_cb(display, render_done, LV_EVENT_RENDER_READY, NULL);
  lv_timer_create(frame, 16, NULL);
}
