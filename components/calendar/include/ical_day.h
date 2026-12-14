// Streaming iCalendar (RFC 5545) parser that keeps only events overlapping
// one local day. Pure C, bounded memory, no allocation.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ICAL_DAY_MAX_EVENTS 16
#define ICAL_LINE_MAX 512
#define ICAL_MAX_EXDATES 16
#define ICAL_MAX_OVERRIDES 16

typedef struct {
  int64_t start, end; // UTC epoch seconds
  bool all_day;
  uint32_t uid_hash;
  char summary[96];
} ical_event_t;

typedef struct {
  // Output.
  ical_event_t events[ICAL_DAY_MAX_EVENTS];
  int count;
  bool truncated;
  // Configuration.
  int64_t day_start; // UTC epoch of local midnight
  int utc_offset_s;  // local = UTC + offset (TZID/floating times use this)
  // Streaming state.
  char line[ICAL_LINE_MAX];
  size_t used;
  bool eol, in_event, line_overflow;
  // Current VEVENT.
  struct {
    int64_t start, end, until, recurrence_id;
    bool all_day, has_end, cancelled, has_rrule;
    int freq, interval, count, bymonthday;
    uint8_t byday_mask;       // bit0 = Sunday
    int byday_ordinal;        // MONTHLY ordinal weekday (e.g. 2MO), 0 = none
    int64_t exdates[ICAL_MAX_EXDATES];
    int exdate_count;
    uint32_t uid_hash;
    char summary[96];
  } cur;
  // RECURRENCE-ID overrides seen anywhere in the file (uid, original start).
  struct {
    uint32_t uid_hash;
    int64_t original_start;
  } overrides[ICAL_MAX_OVERRIDES];
  int override_count;
  uint32_t master_uid[ICAL_DAY_MAX_EVENTS];
  int64_t master_start[ICAL_DAY_MAX_EVENTS]; // occurrence start, 0 if single
} ical_day_t;

void ical_day_init(ical_day_t *p, int64_t day_start_utc, int utc_offset_s);
void ical_day_feed(ical_day_t *p, const char *data, size_t n);
// Flushes the last line, drops overridden occurrences, sorts by time.
void ical_day_finish(ical_day_t *p);
// Days since 1970-01-01 for a civil date (proleptic Gregorian).
int64_t ical_days_from_civil(int y, int m, int d);
