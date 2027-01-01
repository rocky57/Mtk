#ifndef PD10_YT_CLIENT_H
#define PD10_YT_CLIENT_H

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define YT_MAX_RESULTS 4

static int yt_id_char(unsigned char c) {
 return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_';
}

/* Extract 11-char YouTube videoId from bare ID or youtube.com / youtu.be URL. */
static int yt_extract_video_id(const char *in, char *out, size_t cap) {
 if (!in || !*in || !out || cap < 12) return 0;
 while (*in == ' ' || *in == '\t') in++;
 size_t len = strlen(in);
 while (len && (in[len - 1] == ' ' || in[len - 1] == '\r' || in[len - 1] == '\n')) len--;

 /* Bare 11-char ID */
 if (len == 11) {
  int ok = 1;
  for (size_t i = 0; i < 11; i++) if (!yt_id_char((unsigned char)in[i])) ok = 0;
  if (ok) { memcpy(out, in, 11); out[11] = 0; return 1; }
 }

 const char *p = NULL;
 if ((p = strstr(in, "v="))) p += 2;
 else if ((p = strstr(in, "youtu.be/"))) p += 9;
 else if ((p = strstr(in, "/shorts/"))) p += 8;
 else if ((p = strstr(in, "/embed/"))) p += 7;
 else if ((p = strstr(in, "/watch?v="))) p += 9;
 if (!p) return 0;
 for (size_t i = 0; i < 11; i++) {
  if (!p[i] || !yt_id_char((unsigned char)p[i])) return 0;
 }
 if (p[11] && yt_id_char((unsigned char)p[11])) return 0;
 memcpy(out, p, 11);
 out[11] = 0;
 return 1;
}

static int yt_url_encode(const char *in, char *out, size_t cap) {
 static const char hex[] = "0123456789ABCDEF";
 if (!in || !out || cap < 2) return 0;
 size_t w = 0;
 for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
  unsigned char c = *p;
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
   if (w + 1 >= cap) return 0;
   out[w++] = (char)c;
  } else if (c == ' ') {
   if (w + 1 >= cap) return 0;
   out[w++] = '+';
  } else {
   if (w + 3 >= cap) return 0;
   out[w++] = '%';
   out[w++] = hex[c >> 4];
   out[w++] = hex[c & 15];
  }
 }
 out[w] = 0;
 return w > 0;
}

/* Escape a search query for safe inclusion inside a JSON string literal. */
static int yt_json_escape(const char *in, char *out, size_t cap) {
 if (!in || !out || cap < 2) return 0;
 size_t w = 0;
 for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
  unsigned char c = *p;
  if (c < 32) continue;
  if (c == '"' || c == '\\') {
   if (w + 2 >= cap) break;
   out[w++] = '\\';
   out[w++] = (char)c;
  } else {
   if (w + 1 >= cap) break;
   out[w++] = (char)c;
  }
 }
 out[w] = 0;
 return w > 0;
}

/* Accept both compact and pretty-printed JSON. Do not remove whitespace
 * inside string values (titles, server reasons and signed URLs). */
static const char *yt_value(const char *p, const char *limit, const char *key) {
 char pat[64];
 int n = snprintf(pat, sizeof pat, "\"%s\"", key);
 if (n <= 0 || (size_t)n >= sizeof pat) return NULL;
 while (p < limit && (p = strstr(p, pat)) && p < limit) {
  p += n;
  while (p < limit && isspace((unsigned char)*p)) p++;
  if (p >= limit || *p++ != ':') continue;
  while (p < limit && isspace((unsigned char)*p)) p++;
  if (p < limit) return p;
 }
 return NULL;
}

/* Extract JSON string for key in [start, limit), unescaping \/ and \u0026/\u003d. */
static int yt_json_str(const char *start, const char *limit, const char *key,
                       char *out, size_t cap, int allow_pipe) {
 if (!start || !limit || limit <= start || !out || cap < 2) return 0;
 const char *q = yt_value(start, limit, key);
 if (!q || *q++ != '"') return 0;
 size_t w = 0;
 while (q < limit && *q && *q != '"') {
  if (allow_pipe && w + 1 >= cap) return 0;
  unsigned char c = (unsigned char)*q;
  if (c == '\\' && limit - q > 1) {
   char nx = q[1];
   if (nx == 'u' && limit - q > 5 && !strncmp(q + 2, "0026", 4)) {
    if (w + 1 < cap) out[w++] = '&';
    q += 6;
    continue;
   }
   if (nx == 'u' && limit - q > 5 && !strncmp(q + 2, "003d", 4)) {
    if (w + 1 < cap) out[w++] = '=';
    q += 6;
    continue;
   }
   if (nx == '/' || nx == '"' || nx == '\\') {
    if (w + 1 < cap) out[w++] = nx;
    q += 2;
    continue;
   }
   q += 2;
   continue;
  }
  if (c >= 32 && c != '\r' && c != '\n' && (allow_pipe || c != '|')) {
   if (w + 1 < cap) out[w++] = (char)c;
  }
  q++;
 }
 if (allow_pipe && (q >= limit || *q != '"')) return 0;
 out[w] = 0;
 return w > 0;
}

/* Extract nested text inside "<container>":{"runs":[{"text":"..."}]} or {"simpleText":"..."}. */
static int yt_json_nested_text(const char *start, const char *limit, const char *container,
                               char *out, size_t cap) {
 if (!start || !limit || limit <= start || !container || !out || cap < 2) return 0;
 char pat[64];
 int pn = snprintf(pat, sizeof pat, "\"%s\":{", container);
 if (pn <= 0 || (size_t)pn >= sizeof pat) return 0;
 const char *hit = strstr(start, pat);
 if (!hit || hit >= limit) return 0;
 const char *sub_lim = hit + 512;
 if (sub_lim > limit) sub_lim = limit;
 if (yt_json_str(hit + pn, sub_lim, "text", out, cap, 0)) return 1;
 if (yt_json_str(hit + pn, sub_lim, "simpleText", out, cap, 0)) return 1;
 return 0;
}

static long yt_json_num(const char *start, const char *limit, const char *key) {
 if (!start || !limit || limit <= start) return -1;
 const char *q = yt_value(start, limit, key);
 if (!q || (*q != '-' && !isdigit((unsigned char)*q))) return -1;
 char *end = NULL;
 long v = strtol(q, &end, 10);
 return end > q ? v : -1;
}

static void yt_fmt_duration(long secs, char *out, size_t cap) {
 if (secs <= 0) { snprintf(out, cap, "LIVE"); return; }
 if (secs > 359999L) secs = 359999L;
 unsigned h = (unsigned)(secs / 3600L);
 unsigned m = (unsigned)((secs % 3600L) / 60L);
 unsigned s = (unsigned)(secs % 60L);
 if (h > 0U) snprintf(out, cap, "%u:%02u:%02u", h, m, s);
 else snprintf(out, cap, "%u:%02u", m, s);
}

static int yt_seen_id(const char seen[YT_MAX_RESULTS][12], int count, const char *vid) {
 for (int i = 0; i < count; i++) {
  if (!strcmp(seen[i], vid)) return 1;
 }
 return 0;
}

/* Parse YouTube Innertube (/youtubei/v1/search), Invidious (/api/v1/search),
 * or Piped (/search) JSON into up to 4 lines: title|author • mm:ss|videoId\n */
static int yt_parse_search_json(const char *json, char *out, size_t out_cap,
                                char *first_id, size_t first_id_cap,
                                char *first_title, size_t first_title_cap) {
 if (!json || !out || out_cap < 2) return 0;
 out[0] = 0;
 if (first_id && first_id_cap) first_id[0] = 0;
 if (first_title && first_title_cap) first_title[0] = 0;
 const char *end = json + strlen(json);
 size_t ol = 0;
 int count = 0;
 char seen[YT_MAX_RESULTS][12];
 memset(seen, 0, sizeof seen);

 /* 1. Direct YouTube Innertube format ("videoRenderer":{...}) */
 const char *p = json;
 while (count < YT_MAX_RESULTS) {
  const char *cur = strstr(p, "\"videoRenderer\":{");
  if (!cur) break;
  const char *next = strstr(cur + 17, "\"videoRenderer\":{");
  const char *lim = next ? next : end;
  if (lim - cur > 16384) lim = cur + 16384;

  char vid[16] = "", title[72] = "", author[36] = "", dur[32] = "";
  if (yt_json_str(cur, lim, "videoId", vid, sizeof vid, 0) &&
      yt_extract_video_id(vid, vid, sizeof vid) &&
      !yt_seen_id(seen, count, vid) &&
      yt_json_nested_text(cur, lim, "title", title, sizeof title)) {
   if (!yt_json_nested_text(cur, lim, "longBylineText", author, sizeof author) &&
       !yt_json_nested_text(cur, lim, "ownerText", author, sizeof author) &&
       !yt_json_nested_text(cur, lim, "shortBylineText", author, sizeof author))
    snprintf(author, sizeof author, "YouTube");
   if (!yt_json_nested_text(cur, lim, "lengthText", dur, sizeof dur))
    snprintf(dur, sizeof dur, "LIVE");
   int add = snprintf(out + ol, out_cap - ol, "%.71s|%.30s • %.12s|%.11s\n", title, author, dur, vid);
   if (add > 0 && ol + (size_t)add < out_cap) {
    memcpy(seen[count], vid, 12);
    if (count == 0) {
     if (first_id && first_id_cap >= 12) snprintf(first_id, first_id_cap, "%.11s", vid);
     if (first_title && first_title_cap) snprintf(first_title, first_title_cap, "%.71s", title);
    }
    ol += (size_t)add;
    count++;
   }
  }
  if (!next) break;
  p = next;
 }
 if (count > 0) return count;

 /* 2. Invidious format ("videoId":) */
 p = json;
 while (count < YT_MAX_RESULTS) {
  const char *cur = strstr(p, "\"videoId\":\"");
  if (!cur) break;
  const char *obj = cur;
  while (obj > json && *obj != '{') obj--;
  const char *next = strstr(cur + 11, "\"videoId\":\"");
  const char *lim = next ? next : end;

  char vid[16] = "", title[72] = "", author[36] = "", dur[32] = "";
  if (yt_json_str(cur, lim, "videoId", vid, sizeof vid, 0) &&
      yt_extract_video_id(vid, vid, sizeof vid) &&
      !yt_seen_id(seen, count, vid) &&
      yt_json_str(obj, lim, "title", title, sizeof title, 0)) {
   if (!yt_json_str(obj, lim, "author", author, sizeof author, 0))
    snprintf(author, sizeof author, "YouTube");
   long secs = yt_json_num(obj, lim, "lengthSeconds");
   yt_fmt_duration(secs, dur, sizeof dur);
   int add = snprintf(out + ol, out_cap - ol, "%.71s|%.30s • %.12s|%.11s\n", title, author, dur, vid);
   if (add > 0 && ol + (size_t)add < out_cap) {
    memcpy(seen[count], vid, 12);
    if (count == 0) {
     if (first_id && first_id_cap >= 12) snprintf(first_id, first_id_cap, "%.11s", vid);
     if (first_title && first_title_cap) snprintf(first_title, first_title_cap, "%.71s", title);
    }
    ol += (size_t)add;
    count++;
   }
  }
  if (!next) break;
  p = next;
 }
 if (count > 0) return count;

 /* 3. Piped format ("url":"/watch?v=...) */
 p = json;
 while (count < YT_MAX_RESULTS) {
  const char *cur = strstr(p, "\"url\":\"/watch?v=");
  if (!cur) break;
  const char *obj = cur;
  while (obj > json && *obj != '{') obj--;
  const char *next = strstr(cur + 16, "\"url\":\"/watch?v=");
  const char *lim = next ? next : end;

  char raw[64] = "", vid[16] = "", title[72] = "", author[36] = "", dur[32] = "";
  if (yt_json_str(cur, lim, "url", raw, sizeof raw, 0) &&
      yt_extract_video_id(raw, vid, sizeof vid) &&
      !yt_seen_id(seen, count, vid) &&
      yt_json_str(obj, lim, "title", title, sizeof title, 0)) {
   if (!yt_json_str(obj, lim, "uploaderName", author, sizeof author, 0))
    snprintf(author, sizeof author, "YouTube");
   long secs = yt_json_num(obj, lim, "duration");
   yt_fmt_duration(secs, dur, sizeof dur);
   int add = snprintf(out + ol, out_cap - ol, "%.71s|%.30s • %.12s|%.11s\n", title, author, dur, vid);
   if (add > 0 && ol + (size_t)add < out_cap) {
    memcpy(seen[count], vid, 12);
    if (count == 0) {
     if (first_id && first_id_cap >= 12) snprintf(first_id, first_id_cap, "%.11s", vid);
     if (first_title && first_title_cap) snprintf(first_title, first_title_cap, "%.71s", title);
    }
    ol += (size_t)add;
    count++;
   }
  }
  if (!next) break;
  p = next;
 }
 return count;
}

/* Extract up to YT_MAX_RESULTS 11-char videoIds from serialized yt-results lines. */
static int yt_extract_result_ids(const char *lines, char ids[YT_MAX_RESULTS][12]) {
 if (!lines || !ids) return 0;
 int n = 0;
 const char *p = lines;
 while (*p && n < YT_MAX_RESULTS) {
  const char *nl = strchr(p, '\n');
  size_t len = nl ? (size_t)(nl - p) : strlen(p);
  const char *p1 = memchr(p, '|', len);
  const char *p2 = p1 ? memchr(p1 + 1, '|', len - (size_t)(p1 + 1 - p)) : NULL;
  if (p2) {
   size_t rlen = len - (size_t)(p2 + 1 - p);
   if (rlen >= 11) {
    char tmp[16];
    memcpy(tmp, p2 + 1, 11);
    tmp[11] = 0;
    if (yt_extract_video_id(tmp, ids[n], 12)) n++;
   }
  }
  if (!nl) break;
  p = nl + 1;
 }
 return n;
}

/* Limit each lookup to its own JSON object or array. The HTTP prefix may
 * end between entries, so keep complete preceding formats usable. */
static const char *yt_container_end(const char *p, const char *end) {
 if (!p || p >= end || (*p != '[' && *p != '{')) return p;
 int depth = 0, quoted = 0;
 for (; p < end; p++) {
  if (quoted) {
   if (*p == '\\' && p + 1 < end) p++;
   else if (*p == '"') quoted = 0;
  } else if (*p == '"') quoted = 1;
  else if (*p == '[' || *p == '{') depth++;
  else if ((*p == ']' || *p == '}') && --depth == 0) return p;
 }
 return end;
}

/* Extract playabilityStatus.status / reason from YouTube player JSON for diagnostics. */
static int yt_extract_playability(const char *json, char *out, size_t cap) {
 if (!json || !out || cap < 8) return 0;
 out[0] = 0;
 const char *end = json + strlen(json);
 const char *ps = yt_value(json, end, "playabilityStatus");
 if (!ps || *ps != '{') return 0;
 const char *lim = yt_container_end(ps, end - ps > 2048 ? ps + 2048 : end);
 char st[40] = "", rsn[96] = "";
 (void)yt_json_str(ps, lim, "status", st, sizeof st, 0);
 (void)yt_json_str(ps, lim, "reason", rsn, sizeof rsn, 0);
 if (st[0] && rsn[0]) snprintf(out, cap, "%.32s: %.72s", st, rsn);
 else if (st[0]) snprintf(out, cap, "%.32s", st);
 else if (rsn[0]) snprintf(out, cap, "%.95s", rsn);
 return out[0] != 0;
}

/* Extract progressive MP4 (or HLS live / adaptive fallback) stream URL from YouTube
 * Innertube (/youtubei/v1/player), Invidious (/api/v1/videos/<id>), or Piped (/streams/<id>). */
static int yt_parse_video_stream_ex(const char *json, char *mp4_url, size_t mp4_cap,
                                    char *title, size_t title_cap,
                                    char *author, size_t author_cap, int max_w) {
 if (!json || !mp4_url || mp4_cap < 32) return 0;
 if (max_w <= 0) max_w = 640;
 mp4_url[0] = 0;
 const char *end = json + strlen(json);
 const char *vd = yt_value(json, end, "videoDetails");
 const char *meta_start = vd ? vd : json;
 if (title && title_cap) {
  title[0] = 0;
  (void)yt_json_str(meta_start, end, "title", title, title_cap, 0);
 }
 if (author && author_cap) {
  author[0] = 0;
  if (!yt_json_str(meta_start, end, "author", author, author_cap, 0))
   (void)yt_json_str(meta_start, end, "uploader", author, author_cap, 0);
 }

 /* 1. YouTube Innertube: "streamingData" -> "formats":[...] (muxed MP4 H.264+AAC) */
 const char *sd = yt_value(json, end, "streamingData");
 if (sd && *sd == '{') {
  const char *sd_end = yt_container_end(sd, end);
  const char *fmts = yt_value(sd, sd_end, "formats");
  const char *adap = yt_value(sd, sd_end, "adaptiveFormats");
  const char *flim = yt_container_end(fmts, sd_end);
  if (fmts) {
   const char *p = fmts;
   while ((p = strstr(p, "\"url\"")) && p < flim) {
    char u[2560] = "";
    if (yt_json_str(p, flim, "url", u, sizeof u, 1) && strlen(u) < mp4_cap &&
        (!strncmp(u, "https://", 8) || !strncmp(u, "http://", 7))) {
     snprintf(mp4_url, mp4_cap, "%.*s", (int)(mp4_cap - 1U), u);
     return 1;
    }
    p += 5;
   }
  }
  /* Live / iOS HLS manifest fallback (natively playable by Chromecast) */
  char hls[2560] = "";
  if (yt_json_str(sd, sd_end, "hlsManifestUrl", hls, sizeof hls, 1) && strlen(hls) < mp4_cap &&
      (!strncmp(hls, "https://", 8) || !strncmp(hls, "http://", 7))) {
   snprintf(mp4_url, mp4_cap, "%.*s", (int)(mp4_cap - 1U), hls);
   return 1;
  }
  /* Adaptive MP4 fallback when progressive formats are absent: prefer H.264 (avc1) SD (<=480p) over 1080p/AV1 */
  if (adap) {
   const char *p = adap, *adap_end = yt_container_end(adap, sd_end);
   char best_sd[2560] = "", best_avc[2560] = "", best_mp4[2560] = "";
   while ((p = strstr(p, "\"url\"")) && p < adap_end) {
    const char *obj = p;
    while (obj > adap && *obj != '{') obj--;
    const char *nxt = strstr(p + 5, "\"url\"");
    const char *lim = yt_container_end(obj, adap_end);
    char u[2560] = "";
    if (yt_json_str(p, lim, "url", u, sizeof u, 1) && strlen(u) < mp4_cap &&
        (!strncmp(u, "https://", 8) || !strncmp(u, "http://", 7))) {
     const char *vm = strstr(obj, "video/mp4");
     if (vm && vm < lim) {
      const char *avc = strstr(vm, "avc1");
      if (avc && avc < lim) {
       long w = yt_json_num(obj, lim, "width");
       if (w > 0 && w <= (long)max_w && !best_sd[0]) snprintf(best_sd, sizeof best_sd, "%s", u);
       if (!best_avc[0]) snprintf(best_avc, sizeof best_avc, "%s", u);
      } else if (!best_mp4[0]) {
       snprintf(best_mp4, sizeof best_mp4, "%s", u);
      }
     }
    }
    if (!nxt) break;
    p = nxt;
   }
   const char *pick = best_sd[0] ? best_sd : (best_avc[0] ? best_avc : best_mp4);
   if (pick[0]) {
    snprintf(mp4_url, mp4_cap, "%.*s", (int)(mp4_cap - 1U), pick);
    return 1;
   }
  }
 }

 /* 2. Invidious: look inside "formatStreams":[...] */
 const char *sec = yt_value(json, end, "formatStreams");
 if (sec) {
  const char *p = sec, *last = yt_container_end(sec, end);
  while ((p = strstr(p, "\"url\"")) && p < last) {
   char u[2560] = "";
   if (yt_json_str(p, last, "url", u, sizeof u, 1) && strlen(u) < mp4_cap &&
       (!strncmp(u, "https://", 8) || !strncmp(u, "http://", 7))) {
    snprintf(mp4_url, mp4_cap, "%.*s", (int)(mp4_cap - 1U), u);
    return 1;
   }
   p += 5;
  }
 }

 /* 3. Piped: look inside "videoStreams":[...] for "videoOnly":false */
 sec = yt_value(json, end, "videoStreams");
 if (sec) {
  const char *p = sec, *last = yt_container_end(sec, end);
  while ((p = strstr(p, "\"url\"")) && p < last) {
   const char *nxt = strstr(p + 5, "\"url\"");
   const char *obj = p;
   while (obj > sec && *obj != '{') obj--;
   const char *lim = yt_container_end(obj, last);
   const char *vo = yt_value(obj, lim, "videoOnly");
   if (vo && !strncmp(vo, "false", 5)) {
    char u[2560] = "";
    if (yt_json_str(p, lim, "url", u, sizeof u, 1) && strlen(u) < mp4_cap &&
        (!strncmp(u, "https://", 8) || !strncmp(u, "http://", 7))) {
     snprintf(mp4_url, mp4_cap, "%.*s", (int)(mp4_cap - 1U), u);
     return 1;
    }
   }
   if (!nxt) break;
   p = nxt;
  }
 }
 return 0;
}

static __attribute__((unused)) int yt_parse_video_stream(const char *json, char *mp4_url, size_t mp4_cap,
                                 char *title, size_t title_cap,
                                 char *author, size_t author_cap) {
 return yt_parse_video_stream_ex(json, mp4_url, mp4_cap, title, title_cap, author, author_cap, 640);
}

/* Extract an audio/mp4 (AAC) stream URL from adaptiveFormats for audio-only Cast receivers. */
static int yt_parse_audio_stream(const char *json, char *audio_url, size_t audio_cap) {
 if (!json || !audio_url || audio_cap < 32) return 0;
 audio_url[0] = 0;
 const char *end = json + strlen(json);
 const char *sec = yt_value(json, end, "adaptiveFormats");
 if (!sec) sec = yt_value(json, end, "audioStreams");
 if (!sec) return 0;
 end = yt_container_end(sec, end);
 const char *p = sec;
 while ((p = strstr(p, "\"url\"")) && p < end) {
  const char *obj = p;
  while (obj > sec && *obj != '{') obj--;
  const char *nxt = strstr(p + 5, "\"url\"");
  const char *lim = yt_container_end(obj, end);
  char u[2560] = "";
  if (yt_json_str(p, lim, "url", u, sizeof u, 1) && strlen(u) < audio_cap &&
      (!strncmp(u, "https://", 8) || !strncmp(u, "http://", 7))) {
   const char *am = strstr(obj, "audio/mp4");
   if ((am && am < lim) || strstr(u, "mime=audio%2Fmp4")) {
    snprintf(audio_url, audio_cap, "%.*s", (int)(audio_cap - 1U), u);
    return 1;
   }
  }
  if (!nxt) break;
  p = nxt;
 }
 return 0;
}

#endif
