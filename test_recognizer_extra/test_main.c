#include "pcm_resample.h"
#include "shazam_parse.h"
#include "wiim_parse.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, checks;
#define CHECK(c)                                                               \
  do {                                                                         \
    checks++;                                                                  \
    if (!(c)) {                                                                \
      failures++;                                                              \
      fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);    \
    }                                                                          \
  } while (0)

static int yields;
static void count_yield(void) { yields++; }
static int16_t sample_at(const uint8_t *p, size_t i) {
  return (int16_t)(uint16_t)(p[i * 2] | (p[i * 2 + 1] << 8));
}
static double tone_rms(double hz, double amplitude) {
  const size_t n = 48000;
  int16_t *in = malloc(n * sizeof(*in));
  size_t count = pcm_resample_count(n, 48000, 44100);
  uint8_t *out = malloc(count * 2);
  for (size_t i = 0; i < n; i++)
    in[i] = (int16_t)lround(amplitude * sin(2 * M_PI * hz * i / 48000.0));
  CHECK(pcm_resample_s16le(out, count * 2, in, n, 48000, 44100, NULL));
  double sum = 0;
  for (size_t i = 1000; i < count - 1000; i++)
    sum += (double)sample_at(out, i) * sample_at(out, i);
  free(in);
  free(out);
  return sqrt(sum / (count - 2000));
}
static void test_resample(void) {
  CHECK(pcm_resample_count(240000, 48000, 44100) == 220500);
  CHECK(pcm_resample_count(48000, 48000, 48000) == 48000);
  CHECK(pcm_resample_count(0, 48000, 44100) == 0);
  CHECK(pcm_resample_count(100, 1000, 44100) == 0);
  CHECK(pcm_resample_count(100, 48000, 44101) == 0); // 44101 phases > limit

  // 1 kHz sine matches the ideal 44.1 kHz sine (phase-aligned at t=0).
  const size_t n = 48000 * 5;
  int16_t *in = malloc(n * sizeof(*in));
  for (size_t i = 0; i < n; i++)
    in[i] = (int16_t)lround(20000 * sin(2 * M_PI * 1000 * i / 48000.0));
  size_t count = pcm_resample_count(n, 48000, 44100);
  CHECK(count * 2 == 441000); // 5 s, under the 500 KB raw Shazam limit
  uint8_t *out = malloc(count * 2);
  yields = 0;
  CHECK(!pcm_resample_s16le(out, count * 2 - 1, in, n, 48000, 44100, NULL));
  CHECK(!pcm_resample_s16le(NULL, count * 2, in, n, 48000, 44100, NULL));
  CHECK(!pcm_resample_s16le(out, count * 2, NULL, n, 48000, 44100, NULL));
  CHECK(pcm_resample_s16le(out, count * 2, in, n, 48000, 44100, count_yield));
  CHECK(yields == (int)((count + 511) / 512));
  double worst = 0;
  for (size_t i = 100; i < count - 100; i++) {
    double want = 20000 * sin(2 * M_PI * 1000 * i / 44100.0);
    double err = fabs(sample_at(out, i) - want);
    if (err > worst)
      worst = err;
  }
  printf("1 kHz max error: %.1f LSB\n", worst);
  CHECK(worst < 40); // < -54 dB relative to the 20000 peak

  // Full-scale square wave must clip, not wrap around.
  for (size_t i = 0; i < n; i++)
    in[i] = (i / 24) % 2 ? 32767 : -32768;
  CHECK(pcm_resample_s16le(out, count * 2, in, n, 48000, 44100, NULL));
  int wrapped = 0;
  for (size_t i = 1; i < count; i++)
    if (abs(sample_at(out, i) - sample_at(out, i - 1)) > 60000)
      wrapped++;
  CHECK(wrapped == 0);

  // DC is preserved exactly (normalized phases), including the edges.
  for (size_t i = 0; i < n; i++)
    in[i] = -1234;
  CHECK(pcm_resample_s16le(out, count * 2, in, n, 48000, 44100, NULL));
  int dc_ok = 1;
  for (size_t i = 0; i < count; i++)
    dc_ok &= sample_at(out, i) == -1234;
  CHECK(dc_ok);
  CHECK(out[0] == (uint8_t)(-1234 & 0xff)); // little-endian bytes

  // Same rate is a plain little-endian copy.
  in[0] = 0x1234;
  CHECK(pcm_resample_s16le(out, 4, in, 2, 44100, 44100, NULL));
  CHECK(out[0] == 0x34 && out[1] == 0x12);
  free(in);
  free(out);

  // Anti-aliasing: a 23 kHz tone would alias to 21.1 kHz; must be attenuated.
  double pass = tone_rms(5000, 20000), stop = tone_rms(23000, 20000);
  printf("5 kHz rms %.0f, 23 kHz rms %.0f (%.1f dB)\n", pass, stop,
         20 * log10(stop / pass));
  CHECK(pass > 14000 && pass < 14300);
  CHECK(stop < pass * 0.1); // >= 20 dB stop-band attenuation
}

static const char sample[] =
    "{\"matches\":[{\"id\":\"1\",\"offset\":48.000933593,\"timeskew\":0.0003,"
    "\"frequencyskew\":0.0003}],\"location\":{\"accuracy\":0.01},"
    "\"timestamp\":2453123822,\"timezone\":\"Asia/Seoul\",\"tagid\":\"x\","
    "\"track\":{\"layout\":\"5\",\"type\":\"MUSIC\",\"key\":\"52910892\","
    "\"title\":\"Run To You\",\"subtitle\":\"AHOF\","
    "\"images\":{\"background\":\"https://e/b.jpg\","
    "\"coverart\":\"https://is1-ssl.mzstatic.com/a/400x400cc.jpg\","
    "\"coverarthq\":\"https://is1-ssl.mzstatic.com/a/400x400cc.jpg\"},"
    "\"sections\":[{\"type\":\"SONG\",\"metadata\":["
    "{\"title\":\"Album\",\"text\":\"WHO WE ARE\"},"
    "{\"title\":\"Label\",\"text\":\"F&F\"},"
    "{\"title\":\"Released\",\"text\":\"2025\"}]},"
    "{\"type\":\"LYRICS\",\"text\":[\"a\"]}]}}";

static void test_parse(void) {
  shazam_track_t t;
  CHECK(shazam_parse(sample, strlen(sample), &t) == SHAZAM_PARSE_MATCH);
  CHECK(!strcmp(t.title, "Run To You"));
  CHECK(!strcmp(t.artist, "AHOF"));
  CHECK(!strcmp(t.album, "WHO WE ARE"));
  CHECK(!strcmp(t.release, "2025"));
  CHECK(t.offset_ms == 48001);
  CHECK(!strncmp(t.cover, "https://is1-ssl", 15));
  CHECK(!strncmp(t.cover_hq, "https://", 8));

  const char *nomatch = "{\"matches\":[],\"location\":{},\"timestamp\":1,"
                        "\"timezone\":\"Asia/Seoul\",\"tagid\":\"x\"}";
  CHECK(shazam_parse(nomatch, strlen(nomatch), &t) == SHAZAM_PARSE_NO_MATCH);
  CHECK(t.title[0] == 0);
  const char *notitle = "{\"matches\":[{}],\"track\":{\"title\":5}}";
  CHECK(shazam_parse(notitle, strlen(notitle), &t) == SHAZAM_PARSE_NO_MATCH);
  CHECK(shazam_parse("[]", 2, &t) == SHAZAM_PARSE_ERROR);
  CHECK(shazam_parse("not json", 8, &t) == SHAZAM_PARSE_ERROR);
  CHECK(shazam_parse(NULL, 5, &t) == SHAZAM_PARSE_ERROR);
  CHECK(shazam_parse(sample, 0, &t) == SHAZAM_PARSE_ERROR);
  CHECK(shazam_parse(sample, 1, NULL) == SHAZAM_PARSE_ERROR);
  // Every truncation of the sample must be handled without crashing (ASan).
  for (size_t n = 1; n < strlen(sample); n++) {
    char *copy = malloc(n); // no terminator: parser must honor length
    memcpy(copy, sample, n);
    shazam_parse_result_t r = shazam_parse(copy, n, &t);
    CHECK(r == SHAZAM_PARSE_ERROR || r == SHAZAM_PARSE_NO_MATCH ||
          r == SHAZAM_PARSE_MATCH);
    free(copy);
  }

  // Wrong types everywhere, Korean metadata labels, bad offsets and URLs.
  const char *odd =
      "{\"matches\":[{\"offset\":-3}],\"track\":{\"title\":\"밤편지\","
      "\"subtitle\":null,\"images\":{\"coverart\":\"http://insecure/x.jpg\","
      "\"coverarthq\":7},\"sections\":[{\"metadata\":{\"title\":\"Album\"}},"
      "\"str\",{\"metadata\":[1,{\"title\":\"앨범\",\"text\":\"Palette\"},"
      "{\"title\":\"발매일\",\"text\":\"2017.03.24\"}]}]}}";
  CHECK(shazam_parse(odd, strlen(odd), &t) == SHAZAM_PARSE_MATCH);
  CHECK(!strcmp(t.title, "밤편지"));
  CHECK(t.artist[0] == 0 && t.offset_ms == 0);
  CHECK(t.cover[0] == 0 && t.cover_hq[0] == 0);
  CHECK(!strcmp(t.album, "Palette"));
  CHECK(!strcmp(t.release, "2017.03.24"));
  const char *huge_offset = "{\"matches\":[{\"offset\":1e300}],"
                            "\"track\":{\"title\":\"x\"}}";
  CHECK(shazam_parse(huge_offset, strlen(huge_offset), &t) ==
            SHAZAM_PARSE_MATCH &&
        t.offset_ms == 0);

  // UTF-8 safe truncation of an over-long Hangul title (3 bytes per char).
  char long_json[2048] = "{\"matches\":[{}],\"track\":{\"title\":\"";
  for (int i = 0; i < 200; i++)
    strcat(long_json, "가");
  strcat(long_json, "\"}}");
  CHECK(shazam_parse(long_json, strlen(long_json), &t) == SHAZAM_PARSE_MATCH);
  CHECK(strlen(t.title) == 189 && strlen(t.title) % 3 == 0);
}

static void test_wiim(void) {
  // Responses captured from a WiiM Ultra (stopped), plus a playing example.
  const char *stopped =
      "{\"type\":\"0\",\"ch\":\"0\",\"mode\":\"41\",\"loop\":\"4\",\"eq\":\"0\","
      "\"vendor\":\"\",\"status\":\"stop\",\"curpos\":\"0\",\"offset_pts\":\"0\","
      "\"totlen\":\"0\",\"Title\":\"556E6B6E6F776E\",\"Artist\":\"556E6B6E6F776E\","
      "\"Album\":\"556E6B6E6F776E\",\"vol\":\"100\",\"mute\":\"0\"}";
  wiim_status_t st;
  CHECK(wiim_parse_status(stopped, strlen(stopped), &st));
  CHECK(st.state == WIIM_STOPPED && st.mode == 41);
  CHECK(st.title[0] == 0 && st.artist[0] == 0); // "Unknown" placeholder
  // "Run To You" / "AHOF" / hex, Korean album "낮" (EB82AE)
  const char *playing =
      "{\"status\":\"play\",\"mode\":\"31\",\"curpos\":\"184919\",\"totlen\":\"201000\","
      "\"Title\":\"52756E20546F20596F75\",\"Artist\":\"41484F46\",\"Album\":\"EB82AE\"}";
  CHECK(wiim_parse_status(playing, strlen(playing), &st));
  CHECK(st.state == WIIM_PLAYING && st.mode == 31);
  CHECK(st.position_ms == 184919 && st.length_ms == 201000);
  CHECK(strcmp(st.title, "Run To You") == 0 && strcmp(st.artist, "AHOF") == 0);
  CHECK(strcmp(st.album, "\xEB\x82\xAE") == 0);
  const char *plain = "{\"status\":\"pause\",\"Title\":\"Hello World\",\"curpos\":5}";
  CHECK(wiim_parse_status(plain, strlen(plain), &st));
  CHECK(st.state == WIIM_PAUSED && strcmp(st.title, "Hello World") == 0 && st.position_ms == 5);
  CHECK(!wiim_parse_status("{\"mode\":1}", 10, &st)); // no status
  CHECK(!wiim_parse_status("not json", 8, &st));

  const char *meta_unknown =
      "{ \"metaData\": { \"album\": \"unknow\", \"title\": \"unknow\", \"subtitle\": \"unknow\","
      " \"artist\": \"unknow\", \"albumArtURI\": \"un_known\", \"sampleRate\": \"unknow\","
      " \"bitDepth\": \"unknow\", \"bitRate\": \"unknow\", \"trackId\": \"0\" } }";
  wiim_meta_t m;
  CHECK(wiim_parse_meta(meta_unknown, strlen(meta_unknown), &m));
  CHECK(m.title[0] == 0 && m.art_url[0] == 0 && m.sample_rate == 0);
  // documentation example uses keys with a trailing space
  const char *meta =
      "{\"metaData\":{\"album\":\"Album X\",\"title\":\"Song\",\"artist\":\"Band\","
      "\"albumArtURI \":\"https://i.scdn.co/image/abc\",\"sampleRate \":\"44100\","
      "\"bitDepth\":\"16\",\"trackId\":\"spotify:track:1\"}}";
  CHECK(wiim_parse_meta(meta, strlen(meta), &m));
  CHECK(strcmp(m.title, "Song") == 0 && strcmp(m.artist, "Band") == 0);
  CHECK(strcmp(m.art_url, "https://i.scdn.co/image/abc") == 0);
  CHECK(m.sample_rate == 44100 && m.bit_depth == 16);
  CHECK(strcmp(m.track_id, "spotify:track:1") == 0);
  const char *bad_art = "{\"metaData\":{\"albumArtURI\":\"javascript:x\"}}";
  CHECK(wiim_parse_meta(bad_art, strlen(bad_art), &m) && m.art_url[0] == 0);
  CHECK(!wiim_parse_meta("{}", 2, &m));

  char out[8];
  CHECK(wiim_hex_decode("4869", out, sizeof(out)) && strcmp(out, "Hi") == 0);
  CHECK(!wiim_hex_decode("486", out, sizeof(out)));
  CHECK(!wiim_hex_decode("zz", out, sizeof(out)));
  // truncation never splits a UTF-8 sequence: 3x "낮" = 9 bytes into 8
  CHECK(wiim_hex_decode("EB82AEEB82AEEB82AE", out, sizeof(out)) && strlen(out) == 6);
  // every prefix of a malformed document is rejected without crashing (ASan)
  for (size_t n = 0; n < strlen(playing); n++) wiim_parse_status(playing, n, &st);
  for (size_t n = 0; n < strlen(meta); n++) wiim_parse_meta(meta, n, &m);
}

int main(void) {
  test_resample();
  test_parse();
  test_wiim();
  printf("%d checks, %d failures\n", checks, failures);
  return failures != 0;
}
