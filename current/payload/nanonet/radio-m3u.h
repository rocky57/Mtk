/* SPDX-License-Identifier: GPL-2.0-only */
/* Bounded M3U / M3U8 internet radio playlist parser, built-in station presets,
 * and Chromecast metadata helpers for PD10 NanoNet.
 * Zero dynamic allocation; all buffers are strictly bounded and validated. */
#ifndef PD10_RADIO_M3U_H
#define PD10_RADIO_M3U_H

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define RADIO_M3U_MAX_STATIONS 30
#define RADIO_M3U_NAME_CAP 128
#define RADIO_M3U_GROUP_CAP 64
#define RADIO_M3U_URL_CAP 512

struct radio_station {
 char name[RADIO_M3U_NAME_CAP];
 char group[RADIO_M3U_GROUP_CAP];
 char url[RADIO_M3U_URL_CAP];
 char logo[RADIO_M3U_URL_CAP];
};

/* Curated free internet radio stations available offline as presets before
 * fetching live M3U playlists from Radio Browser API. */
static const struct radio_station radio_presets[] = {
 { "Radio Nowy Świat", "Polska / Muzyka", "https://stream.rcs.revma.com/ypqt40u0x1zuv", "" },
 { "Radio 357", "Polska / Muzyka", "https://stream.rcs.revma.com/ye5kghkgcm0uv", "" },
 { "RMF FM", "Polska / Pop", "https://rs6-krk2.rmfstream.pl/rmf_fm", "" },
 { "Radio ZET", "Polska / Pop", "https://zt02.cdn.eurozet.pl/zet-net.mp3", "" },
 { "Antyradio", "Polska / Rock", "https://an01.cdn.eurozet.pl/ant-waw.mp3", "" },
 { "Chillizet", "Polska / Chill", "https://ch01.cdn.eurozet.pl/chi-waw.mp3", "" },
 { "TOK FM", "Polska / News", "https://radiostream.pl/tuba10-1.mp3", "" },
 { "PR Trójka", "Polska / Publiczne", "https://stream3.polskieradio.pl:8954/;", "" },
 { "SomaFM Groove Salad", "Ambient / Chill", "https://ice1.somafm.com/groovesalad-128-mp3", "" },
 { "SomaFM Drone Zone", "Ambient / Space", "https://ice1.somafm.com/dronezone-128-mp3", "" },
 { "SomaFM Indie Pop", "Indie / Alt", "https://ice1.somafm.com/indiepop-128-mp3", "" },
 { "FIP Radio France", "Eclectic / Jazz", "https://icecast.radiofrance.fr/fip-midfi.mp3", "" },
};

#define RADIO_PRESET_COUNT ((int)(sizeof radio_presets / sizeof *radio_presets))

/* Built-in Radio Browser M3U endpoints (no API key required). */
static const char *radio_browser_host = "de1.api.radio-browser.info";
static const char *radio_browser_pl_uri = "/m3u/stations/bycountrycodeexact/PL?limit=30&order=clickcount&reverse=true&hidebroken=true";
static const char *radio_browser_top_uri = "/m3u/stations/topclick/30?hidebroken=true";

static int radio_url_ok(const char *s) {
 if (!s) return 0;
 int is_http = !strncmp(s, "http://", 7);
 int is_https = !strncmp(s, "https://", 8);
 if (!is_http && !is_https) return 0;
 const char *host = s + (is_https ? 8 : 7);
 if (!*host || *host == '/' || *host == ':' || *host == '?') return 0;
 size_t len = 0;
 for (const char *p = s; *p; p++) {
  unsigned char c = (unsigned char)*p;
  if (c <= 32 || c >= 127 || c == '"' || c == '\\' || c == '<' || c == '>') return 0;
  if (++len >= RADIO_M3U_URL_CAP) return 0;
 }
 return 1;
}

static void radio_sanitize_text(char *dst, size_t cap, const char *src, size_t len) {
 if (!cap) return;
 size_t out = 0;
 for (size_t i = 0; i < len && out + 1 < cap; i++) {
  unsigned char c = (unsigned char)src[i];
  if (c < 32 || c == 127) c = ' ';
  dst[out++] = (char)c;
 }
 while (out && dst[out - 1] == ' ') out--;
 dst[out] = 0;
}

static void radio_extract_attr(const char *extinf, const char *key, char *out, size_t cap) {
 if (!cap) return;
 out[0] = 0;
 size_t klen = strlen(key);
 const char *p = extinf;
 while ((p = strstr(p, key)) != NULL) {
  if (p > extinf && (isalnum((unsigned char)p[-1]) || p[-1] == '-' || p[-1] == '_')) {
   p += klen;
   continue;
  }
  const char *v = p + klen;
  if (*v != '=') { p = v; continue; }
  v++;
  if (*v != '"') { p = v; continue; }
  v++;
  const char *end = strchr(v, '"');
  if (!end) return;
  radio_sanitize_text(out, cap, v, (size_t)(end - v));
  return;
 }
}

static int radio_parse_m3u(const char *body, size_t body_len,
                           struct radio_station *out, int max_out) {
 if (!body || !out || max_out <= 0) return 0;
 int count = 0;
 int have_info = 0;
 char pending_name[RADIO_M3U_NAME_CAP] = "";
 char pending_group[RADIO_M3U_GROUP_CAP] = "";
 char pending_logo[RADIO_M3U_URL_CAP] = "";

 size_t pos = 0;
 /* Skip UTF-8 BOM if present */
 if (body_len >= 3 && (unsigned char)body[0] == 0xef &&
     (unsigned char)body[1] == 0xbb && (unsigned char)body[2] == 0xbf) {
  pos = 3;
 }
 while (pos < body_len && count < max_out) {
  size_t line_start = pos;
  while (pos < body_len && body[pos] != '\n' && body[pos] != '\r') pos++;
  size_t line_len = pos - line_start;
  while (pos < body_len && (body[pos] == '\n' || body[pos] == '\r')) pos++;

  /* Trim leading spaces */
  const char *line = body + line_start;
  while (line_len && (*line == ' ' || *line == '\t')) { line++; line_len--; }
  while (line_len && (line[line_len - 1] == ' ' || line[line_len - 1] == '\t')) line_len--;
  if (!line_len) continue;

  if (line_len >= 8 && !strncmp(line, "#EXTINF:", 8)) {
   char info[1024];
   size_t copy = line_len < sizeof info - 1 ? line_len : sizeof info - 1;
   memcpy(info, line, copy);
   info[copy] = 0;
   radio_extract_attr(info, "tvg-logo", pending_logo, sizeof pending_logo);
   if (pending_logo[0] && !radio_url_ok(pending_logo)) pending_logo[0] = 0;
   radio_extract_attr(info, "group-title", pending_group, sizeof pending_group);
   const char *comma = strrchr(info, ',');
   if (comma) {
    const char *title = comma + 1;
    while (*title == ' ' || *title == '\t') title++;
    radio_sanitize_text(pending_name, sizeof pending_name, title, strlen(title));
   } else {
    pending_name[0] = 0;
   }
   have_info = 1;
   continue;
  }
  if (line[0] == '#') continue;

  /* Stream URL candidate */
  char url[RADIO_M3U_URL_CAP];
  if (line_len >= sizeof url) {
   have_info = 0;
   pending_name[0] = pending_group[0] = pending_logo[0] = 0;
   continue;
  }
  memcpy(url, line, line_len);
  url[line_len] = 0;
  if (!radio_url_ok(url)) {
   have_info = 0;
   pending_name[0] = pending_group[0] = pending_logo[0] = 0;
   continue;
  }

  /* Deduplicate identical stream URLs */
  int dup = 0;
  for (int i = 0; i < count; i++) {
   if (!strcmp(out[i].url, url)) { dup = 1; break; }
  }
  if (!dup) {
   struct radio_station *st = &out[count++];
   memset(st, 0, sizeof *st);
   snprintf(st->url, sizeof st->url, "%s", url);
   if (have_info && pending_name[0]) {
    snprintf(st->name, sizeof st->name, "%s", pending_name);
   } else {
    snprintf(st->name, sizeof st->name, "Radio #%d", count);
   }
   snprintf(st->group, sizeof st->group, "%s",
            (have_info && pending_group[0]) ? pending_group : "Radio internetowe");
   if (have_info && pending_logo[0]) {
    snprintf(st->logo, sizeof st->logo, "%s", pending_logo);
   }
  }
  have_info = 0;
  pending_name[0] = pending_group[0] = pending_logo[0] = 0;
 }
 return count;
}

static int radio_ends_ci(const char *s, const char *suffix) {
 size_t n = strlen(s), m = strlen(suffix);
 if (n < m) return 0;
 for (size_t i = 0; i < m; i++) {
  if (tolower((unsigned char)s[n - m + i]) != tolower((unsigned char)suffix[i])) return 0;
 }
 return 1;
}

static const char *radio_content_type(const char *url) {
 if (!url) return "audio/mpeg";
 /* Strip query string for suffix matching */
 char path[RADIO_M3U_URL_CAP];
 size_t n = strcspn(url, "?#");
 if (n >= sizeof path) n = sizeof path - 1;
 memcpy(path, url, n);
 path[n] = 0;
 if (radio_ends_ci(path, ".m3u8")) return "application/x-mpegURL";
 if (radio_ends_ci(path, ".aac") || radio_ends_ci(path, ".aacp")) return "audio/aac";
 if (radio_ends_ci(path, ".ogg") || radio_ends_ci(path, ".opus")) return "audio/ogg";
 if (radio_ends_ci(path, ".flac")) return "audio/flac";
 if (radio_ends_ci(path, ".wav")) return "audio/wav";
 return "audio/mpeg";
}

/* JSON-escape a UTF-8 string safely for Chromecast LOAD metadata payloads. */
static size_t radio_json_escape(char *out, size_t cap, const char *src) {
 if (!cap) return 0;
 size_t used = 0;
 for (const char *p = src ? src : ""; *p && used + 2 < cap; p++) {
  unsigned char c = (unsigned char)*p;
  if (c == '"' || c == '\\') {
   if (used + 3 >= cap) break;
   out[used++] = '\\';
   out[used++] = (char)c;
  } else if (c < 32 || c == 127) {
   out[used++] = ' ';
  } else {
   out[used++] = (char)c;
  }
 }
 out[used] = 0;
 return used;
}

#endif
