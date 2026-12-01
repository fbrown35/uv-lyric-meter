#pragma once
#include "ical_day.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  ical_event_t events[ICAL_DAY_MAX_EVENTS];
  int count;
  bool configured, loaded, truncated;
  int64_t day_start;     // UTC epoch of the local day the list belongs to
  uint32_t generation;   // increments on each successful refresh
} calendar_today_t;

void calendar_service_start(void);
// Asks the worker to refresh soon (e.g. when the sleep screen opens).
void calendar_service_refresh(void);
// Copies the latest result; cheap, safe from the LVGL task.
void calendar_service_get(calendar_today_t *out);
