#include "ical_day.h"
#include <stdlib.h>
#include <string.h>

enum { FREQ_NONE, FREQ_DAILY, FREQ_WEEKLY, FREQ_MONTHLY, FREQ_YEARLY };
static const char *const WEEKDAYS[7] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};

int64_t ical_days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  int64_t era = (y >= 0 ? y : y - 399) / 400;
  int64_t yoe = y - era * 400;
  int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
static void civil_from_days(int64_t z, int *y, int *m, int *d) {
  z += 719468;
  int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  int64_t doe = z - era * 146097;
  int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int64_t mp = (5 * doy + 2) / 153;
  *d = (int)(doy - (153 * mp + 2) / 5 + 1);
  *m = (int)(mp < 10 ? mp + 3 : mp - 9);
  *y = (int)(yoe + era * 400 + (*m <= 2));
}
static int64_t floor_div(int64_t a, int64_t b) {
  return a / b - ((a % b != 0) && ((a < 0) != (b < 0)));
}
static int weekday(int64_t days) { return (int)(((days + 4) % 7 + 7) % 7); }

static uint32_t hash(const char *s) {
  uint32_t h = 2166136261u;
  while (*s)
    h = (h ^ (uint8_t)*s++) * 16777619u;
  return h;
}
static bool digits(const char *s, int n, int *out) {
  int v = 0;
  for (int i = 0; i < n; i++) {
    if (s[i] < '0' || s[i] > '9')
      return false;
    v = v * 10 + (s[i] - '0');
  }
  *out = v;
  return true;
}
// Parses DATE or DATE-TIME. Returns false if malformed.
static bool parse_time(const ical_day_t *p, const char *v, int64_t *out,
                       bool *all_day) {
  int y, mo, d, h = 0, mi = 0, s = 0;
  if (!digits(v, 4, &y) || !digits(v + 4, 2, &mo) || !digits(v + 6, 2, &d) ||
      mo < 1 || mo > 12 || d < 1 || d > 31)
    return false;
  bool date_only = v[8] != 'T';
  if (!date_only && (!digits(v + 9, 2, &h) || !digits(v + 11, 2, &mi) ||
                     !digits(v + 13, 2, &s)))
    return false;
  int64_t t = ical_days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
  if (date_only || v[15] != 'Z')
    t -= p->utc_offset_s; // floating or TZID: treated as device local time
  *out = t;
  if (all_day)
    *all_day = date_only;
  return true;
}
static int64_t parse_duration(const char *v) {
  int sign = 1;
  if (*v == '-' || *v == '+')
    sign = *v++ == '-' ? -1 : 1;
  if (*v++ != 'P')
    return 0;
  int64_t total = 0, n = 0;
  for (; *v; v++) {
    if (*v >= '0' && *v <= '9') {
      n = n * 10 + (*v - '0');
      continue;
    }
    switch (*v) {
    case 'W': total += n * 604800; break;
    case 'D': total += n * 86400; break;
    case 'H': total += n * 3600; break;
    case 'M': total += n * 60; break;
    case 'S': total += n; break;
    default: break; // 'T'
    }
    n = 0;
  }
  return sign * total;
}

static int weekday_code(const char *s) {
  for (int i = 0; i < 7; i++)
    if (s[0] == WEEKDAYS[i][0] && s[1] == WEEKDAYS[i][1])
      return i;
  return -1;
}
static void parse_rrule(ical_day_t *p, char *v) {
  p->cur.has_rrule = true;
  p->cur.interval = 1;
  for (char *part = strtok(v, ";"); part; part = strtok(NULL, ";")) {
    char *eq = strchr(part, '=');
    if (!eq)
      continue;
    *eq++ = 0;
    if (!strcmp(part, "FREQ")) {
      p->cur.freq = !strcmp(eq, "DAILY")     ? FREQ_DAILY
                    : !strcmp(eq, "WEEKLY")  ? FREQ_WEEKLY
                    : !strcmp(eq, "MONTHLY") ? FREQ_MONTHLY
                    : !strcmp(eq, "YEARLY")  ? FREQ_YEARLY
                                             : -1; // unsupported: skip event
    } else if (!strcmp(part, "INTERVAL")) {
      p->cur.interval = atoi(eq) > 0 ? atoi(eq) : 1;
    } else if (!strcmp(part, "COUNT")) {
      p->cur.count = atoi(eq);
    } else if (!strcmp(part, "UNTIL")) {
      if (!parse_time(p, eq, &p->cur.until, NULL))
        p->cur.until = 0;
      else if (eq[8] != 'T')
        p->cur.until += 86400 - 1; // inclusive whole day
    } else if (!strcmp(part, "BYMONTHDAY")) {
      p->cur.bymonthday = atoi(eq);
    } else if (!strcmp(part, "BYDAY")) {
      for (char *day = eq; *day;) {
        int ordinal = (int)strtol(day, &day, 10);
        int wd = weekday_code(day);
        if (wd < 0) {
          p->cur.freq = -1;
          return;
        }
        p->cur.byday_mask |= (uint8_t)(1u << wd);
        if (ordinal)
          p->cur.byday_ordinal = ordinal;
        day += 2;
        if (*day == ',')
          day++;
      }
    }
  }
}
// True if the recurrence pattern (ignoring COUNT/UNTIL/EXDATE) has an
// occurrence on local day `day`; `first` is the local day of DTSTART.
static bool pattern_matches(const ical_day_t *p, int64_t first, int64_t day) {
  if (day < first)
    return false;
  int iv = p->cur.interval;
  int fy, fm, fd, y, m, d;
  civil_from_days(first, &fy, &fm, &fd);
  civil_from_days(day, &y, &m, &d);
  switch (p->cur.freq) {
  case FREQ_DAILY:
    return (day - first) % iv == 0;
  case FREQ_WEEKLY: {
    uint8_t mask = p->cur.byday_mask ? p->cur.byday_mask
                                     : (uint8_t)(1u << weekday(first));
    if (!(mask & (1u << weekday(day))))
      return false;
    int64_t w0 = first - (weekday(first) + 6) % 7; // weeks start Monday
    int64_t w1 = day - (weekday(day) + 6) % 7;
    return ((w1 - w0) / 7) % iv == 0;
  }
  case FREQ_MONTHLY: {
    if (((y - fy) * 12 + (m - fm)) % iv != 0)
      return false;
    if (p->cur.byday_ordinal && p->cur.byday_mask) {
      if (!(p->cur.byday_mask & (1u << weekday(day))))
        return false;
      int n = p->cur.byday_ordinal;
      if (n > 0)
        return (d - 1) / 7 + 1 == n;
      int ny = m == 12 ? y + 1 : y, nm = m == 12 ? 1 : m + 1;
      int64_t days_left = ical_days_from_civil(ny, nm, 1) - day - 1;
      return days_left / 7 + 1 == -n;
    }
    return d == (p->cur.bymonthday > 0 ? p->cur.bymonthday : fd);
  }
  case FREQ_YEARLY:
    return (y - fy) % iv == 0 && m == fm && d == fd;
  default:
    return false;
  }
}
static int64_t occurrence_start(const ical_day_t *p, int64_t day) {
  int64_t tod = ((p->cur.start + p->utc_offset_s) % 86400 + 86400) % 86400;
  return day * 86400 + tod - p->utc_offset_s;
}
static bool occurs_on(const ical_day_t *p, int64_t first, int64_t day,
                      int64_t *start) {
  if (!pattern_matches(p, first, day))
    return false;
  int64_t s = occurrence_start(p, day);
  if (p->cur.until && s > p->cur.until)
    return false;
  for (int i = 0; i < p->cur.exdate_count; i++)
    if (p->cur.exdates[i] == s)
      return false;
  if (p->cur.count > 0) {
    int n = 0; // occurrences before `day`; stops as soon as COUNT is used up
    for (int64_t k = first; k < day && n < p->cur.count; k++)
      n += pattern_matches(p, first, k);
    if (n >= p->cur.count)
      return false;
  }
  *start = s;
  return true;
}

static void add_event(ical_day_t *p, int64_t start, int64_t end,
                      int64_t master_occurrence) {
  if (p->count >= ICAL_DAY_MAX_EVENTS) {
    p->truncated = true;
    return;
  }
  ical_event_t *e = &p->events[p->count];
  e->start = start;
  e->end = end;
  e->all_day = p->cur.all_day;
  e->uid_hash = p->cur.uid_hash;
  memcpy(e->summary, p->cur.summary, sizeof(e->summary));
  p->master_uid[p->count] = p->cur.uid_hash;
  p->master_start[p->count] = master_occurrence;
  p->count++;
}
static bool overlaps(const ical_day_t *p, int64_t s, int64_t e) {
  int64_t day_end = p->day_start + 86400;
  if (e <= s) // zero-length events count if they start today
    return s >= p->day_start && s < day_end;
  return s < day_end && e > p->day_start;
}
static void end_event(ical_day_t *p) {
  if (p->cur.cancelled || p->cur.freq < 0 || !p->cur.start)
    return;
  if (p->cur.recurrence_id && p->override_count < ICAL_MAX_OVERRIDES) {
    p->overrides[p->override_count].uid_hash = p->cur.uid_hash;
    p->overrides[p->override_count++].original_start = p->cur.recurrence_id;
  }
  int64_t length = p->cur.has_end ? p->cur.end - p->cur.start
                                  : (p->cur.all_day ? 86400 : 0);
  if (length < 0)
    length = 0;
  if (!p->cur.has_rrule || p->cur.recurrence_id) {
    if (overlaps(p, p->cur.start, p->cur.start + length))
      add_event(p, p->cur.start, p->cur.start + length, 0);
    return;
  }
  if (p->cur.freq == FREQ_NONE)
    return;
  int64_t first = floor_div(p->cur.start + p->utc_offset_s, 86400);
  int64_t today = floor_div(p->day_start + p->utc_offset_s, 86400);
  int64_t span = length / 86400 + 1; // earlier days whose instance reaches today
  for (int64_t day = today - span; day <= today; day++) {
    int64_t s;
    if (occurs_on(p, first, day, &s) && overlaps(p, s, s + length))
      add_event(p, s, s + length, s);
  }
}
static void unescape(char *dst, size_t cap, const char *src) {
  size_t n = 0;
  for (; *src && n + 1 < cap; src++) {
    char c = *src;
    if (c == '\\' && src[1]) {
      c = *++src;
      if (c == 'n' || c == 'N')
        c = ' ';
    }
    dst[n++] = c;
  }
  // Do not leave a truncated UTF-8 sequence at the end.
  size_t lead = n;
  while (lead && ((uint8_t)dst[lead - 1] & 0xC0) == 0x80)
    lead--;
  if (lead) {
    uint8_t b = (uint8_t)dst[lead - 1];
    size_t len = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
    if (lead - 1 + len > n)
      n = lead - 1;
  }
  dst[n] = 0;
}

static void process_line(ical_day_t *p) {
  char *line = p->line;
  line[p->used] = 0;
  if (!strcmp(line, "BEGIN:VEVENT")) {
    memset(&p->cur, 0, sizeof(p->cur));
    p->in_event = true;
    return;
  }
  if (!p->in_event)
    return;
  if (!strcmp(line, "END:VEVENT")) {
    p->in_event = false;
    end_event(p);
    return;
  }
  // Split NAME;PARAMS:VALUE, ignoring ':' inside quoted parameter values.
  char *value = NULL;
  bool quoted = false;
  for (char *c = line; *c; c++) {
    if (*c == '"')
      quoted = !quoted;
    else if (*c == ':' && !quoted) {
      *c = 0;
      value = c + 1;
      break;
    }
  }
  if (!value)
    return;
  char *params = strchr(line, ';');
  if (params)
    *params++ = 0;
  const char *name = line;
  if (!strcmp(name, "DTSTART")) {
    if (!parse_time(p, value, &p->cur.start, &p->cur.all_day))
      p->cur.freq = -1;
  } else if (!strcmp(name, "DTEND")) {
    p->cur.has_end = parse_time(p, value, &p->cur.end, NULL);
  } else if (!strcmp(name, "DURATION")) {
    p->cur.end = p->cur.start + parse_duration(value); // DTSTART precedes it
    p->cur.has_end = true;
  } else if (!strcmp(name, "SUMMARY")) {
    unescape(p->cur.summary, sizeof(p->cur.summary), value);
  } else if (!strcmp(name, "UID")) {
    p->cur.uid_hash = hash(value);
  } else if (!strcmp(name, "STATUS")) {
    p->cur.cancelled = !strcmp(value, "CANCELLED");
  } else if (!strcmp(name, "RRULE")) {
    parse_rrule(p, value);
  } else if (!strcmp(name, "RECURRENCE-ID")) {
    parse_time(p, value, &p->cur.recurrence_id, NULL);
  } else if (!strcmp(name, "EXDATE")) {
    for (char *v = value; v && *v;) {
      char *next = strchr(v, ',');
      if (next)
        *next++ = 0;
      int64_t t;
      if (p->cur.exdate_count < ICAL_MAX_EXDATES && parse_time(p, v, &t, NULL))
        p->cur.exdates[p->cur.exdate_count++] = t;
      v = next;
    }
  }
}
void ical_day_init(ical_day_t *p, int64_t day_start_utc, int utc_offset_s) {
  memset(p, 0, sizeof(*p));
  p->day_start = day_start_utc;
  p->utc_offset_s = utc_offset_s;
}
void ical_day_feed(ical_day_t *p, const char *data, size_t n) {
  for (size_t i = 0; i < n; i++) {
    char c = data[i];
    if (c == '\r')
      continue;
    if (p->eol) {
      p->eol = false;
      if (c == ' ' || c == '\t')
        continue; // folded continuation line
      process_line(p);
      p->used = 0;
    }
    if (c == '\n') {
      p->eol = true;
      continue;
    }
    if (p->used + 1 < sizeof(p->line))
      p->line[p->used++] = c;
  }
}
static int compare(const void *a, const void *b) {
  const ical_event_t *x = a, *y = b;
  if (x->all_day != y->all_day)
    return x->all_day ? -1 : 1;
  return x->start < y->start ? -1 : x->start > y->start;
}
void ical_day_finish(ical_day_t *p) {
  if (p->eol || p->used) {
    process_line(p);
    p->used = 0;
    p->eol = false;
  }
  int kept = 0;
  for (int i = 0; i < p->count; i++) {
    bool overridden = false;
    for (int k = 0; k < p->override_count && p->master_start[i]; k++)
      if (p->overrides[k].uid_hash == p->master_uid[i] &&
          p->overrides[k].original_start == p->master_start[i])
        overridden = true;
    if (!overridden) {
      p->master_uid[kept] = p->master_uid[i];
      p->master_start[kept] = p->master_start[i];
      p->events[kept++] = p->events[i];
    }
  }
  p->count = kept;
  qsort(p->events, (size_t)p->count, sizeof(p->events[0]), compare);
}
