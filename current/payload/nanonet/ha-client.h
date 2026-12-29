#ifndef PD10_HA_CLIENT_H
#define PD10_HA_CLIENT_H

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define HA_MAX_ENTITIES 12

static int ha_host_ok(const char *s) {
 if (!s || !*s) return 0;
 size_t n = strlen(s);
 if (n >= 96) return 0;
 for (size_t i = 0; i < n; i++) {
  unsigned char c = (unsigned char)s[i];
  if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_'))
   return 0;
 }
 return 1;
}

static int ha_token_ok(const char *s) {
 if (!s || !*s) return 0;
 size_t n = strlen(s);
 if (n >= 256) return 0;
 for (size_t i = 0; i < n; i++) {
  unsigned char c = (unsigned char)s[i];
  if (c < 33 || c > 126) return 0;
 }
 return 1;
}

static int ha_entity_ok(const char *s) {
 if (!s || !*s) return 0;
 size_t n = strlen(s);
 if (n >= 64) return 0;
 const char *dot = strchr(s, '.');
 if (!dot || dot == s || !dot[1]) return 0;
 for (size_t i = 0; i < n; i++) {
  unsigned char c = (unsigned char)s[i];
  if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_'))
   return 0;
 }
 return 1;
}

static int ha_domain_interesting(const char *eid) {
 static const char *const keep[] = {
  "camera.", "light.", "switch.", "climate.", "sensor.", "fan.", "cover.", "scene."
 };
 for (size_t i = 0; i < sizeof keep / sizeof *keep; i++) {
  if (!strncmp(eid, keep[i], strlen(keep[i]))) return 1;
 }
 return 0;
}

static int ha_parse_http_status(const char *resp) {
 if (!resp || strncmp(resp, "HTTP/1.", 7) != 0) return 0;
 const char *sp = strchr(resp, ' ');
 if (!sp) return 0;
 while (*sp == ' ') sp++;
 int code = 0;
 for (int i = 0; i < 3; i++) {
  if (sp[i] < '0' || sp[i] > '9') return 0;
  code = code * 10 + (sp[i] - '0');
 }
 return code;
}

/* Extract a JSON string value for key inside [start, limit) with minimal unescape. */
static int ha_json_field(const char *start, const char *limit, const char *key,
                         char *out, size_t cap) {
 if (!start || !limit || limit <= start || !out || cap < 2) return 0;
 char pat[64];
 int pn = snprintf(pat, sizeof pat, "\"%s\":\"", key);
 if (pn <= 0 || (size_t)pn >= sizeof pat) return 0;
 const char *p = start;
 while (p + pn < limit) {
  const char *hit = strstr(p, pat);
  if (!hit || hit >= limit) return 0;
  const char *q = hit + pn;
  size_t w = 0;
  while (q < limit && *q && *q != '"') {
   unsigned char c = (unsigned char)*q;
   if (c == '\\' && q + 1 < limit) {
    char nx = q[1];
    if (nx == 'u' && q + 5 < limit && !strncmp(q + 2, "00b0", 4)) {
     if (w + 2 < cap) { out[w++] = (char)0xc2; out[w++] = (char)0xb0; }
     q += 6;
     continue;
    }
    if (nx == '"' || nx == '\\' || nx == '/') {
     if (w + 1 < cap) out[w++] = nx;
     q += 2;
     continue;
    }
    q += 2;
    continue;
   }
   if (c >= 32 && c != '|' && c != '\r' && c != '\n') {
    if (w + 1 < cap) out[w++] = (char)c;
   }
   q++;
  }
  out[w] = 0;
  return w > 0;
 }
 return 0;
}

/* Parse /api/states JSON response into lines: entity_id|friendly_name|state_with_unit\n
 * Pass 0 prioritizes camera.* entities so cameras are never crowded out by sensors. */
static int ha_parse_states(const char *resp, char *out, size_t out_cap) {
 if (!resp || !out || out_cap < 2) return 0;
 out[0] = 0;
 const char *body = strstr(resp, "\r\n\r\n");
 const char *start_body = body ? body + 4 : resp;
 const char *end = start_body + strlen(start_body);
 size_t ol = 0;
 int count = 0;

 for (int pass = 0; pass < 2 && count < HA_MAX_ENTITIES; pass++) {
  const char *p = start_body;
  while (count < HA_MAX_ENTITIES) {
   const char *cur = strstr(p, "\"entity_id\":\"");
   if (!cur) break;
   const char *next = strstr(cur + 13, "\"entity_id\":\"");
   const char *lim = next ? next : end;

   char eid[64] = "", st[32] = "", fname[64] = "", unit[16] = "";
   if (ha_json_field(cur, lim, "entity_id", eid, sizeof eid) &&
       ha_domain_interesting(eid) &&
       ((pass == 0 && !strncmp(eid, "camera.", 7)) ||
        (pass == 1 && strncmp(eid, "camera.", 7) != 0)) &&
       ha_json_field(cur, lim, "state", st, sizeof st)) {
    if (!ha_json_field(cur, lim, "friendly_name", fname, sizeof fname))
     snprintf(fname, sizeof fname, "%.63s", eid);
    char disp_st[52];
    if (ha_json_field(cur, lim, "unit_of_measurement", unit, sizeof unit) &&
        strcmp(st, "unavailable") && strcmp(st, "unknown"))
     snprintf(disp_st, sizeof disp_st, "%.31s %.15s", st, unit);
    else
     snprintf(disp_st, sizeof disp_st, "%.31s", st);

    int add = snprintf(out + ol, out_cap - ol, "%.63s|%.63s|%.51s\n", eid, fname, disp_st);
    if (add > 0 && ol + (size_t)add < out_cap) {
     ol += (size_t)add;
     count++;
    }
   }
   if (!next) break;
   p = next;
  }
 }
 return count;
}

static int ha_build_http_req(const char *cmd, const char *host, const char *port,
                             const char *token, const char *ent,
                             char *out, size_t cap) {
 if (!cmd || !ha_host_ok(host) || !port || !*port || !out || cap < 256) return -1;
 int has_tok = token && ha_token_ok(token);
 if (!strcmp(cmd, "camera") && ent && ha_entity_ok(ent) && !strncmp(ent, "camera.", 7)) {
  int n = snprintf(out, cap,
   "GET /api/camera_proxy/%.63s HTTP/1.1\r\n"
   "Host: %.95s:%.8s\r\n"
   "%s%.255s%s"
   "Connection: close\r\n\r\n",
   ent, host, port,
   has_tok ? "Authorization: Bearer " : "", has_tok ? token : "", has_tok ? "\r\n" : "");
  return (n > 0 && (size_t)n < cap) ? n : -1;
 }
 if (!strcmp(cmd, "toggle") && ent && ha_entity_ok(ent)) {
  char dom[32] = "homeassistant";
  const char *dot = strchr(ent, '.');
  if (dot && (size_t)(dot - ent) < sizeof dom) {
   memcpy(dom, ent, (size_t)(dot - ent));
   dom[dot - ent] = 0;
  }
  const char *svc = !strcmp(dom, "scene") ? "turn_on" : "toggle";
  char body[160];
  snprintf(body, sizeof body, "{\"entity_id\":\"%.63s\"}", ent);
  int n = snprintf(out, cap,
   "POST /api/services/%.31s/%s HTTP/1.1\r\n"
   "Host: %.95s:%.8s\r\n"
   "%s%.255s%s"
   "Content-Type: application/json\r\n"
   "Content-Length: %zu\r\n"
   "Connection: close\r\n\r\n"
   "%.159s",
   dom, svc, host, port,
   has_tok ? "Authorization: Bearer " : "", has_tok ? token : "", has_tok ? "\r\n" : "",
   strlen(body), body);
  return (n > 0 && (size_t)n < cap) ? n : -1;
 }
 int n = snprintf(out, cap,
  "GET /api/states HTTP/1.1\r\n"
  "Host: %.95s:%.8s\r\n"
  "%s%.255s%s"
  "Connection: close\r\n\r\n",
  host, port,
  has_tok ? "Authorization: Bearer " : "", has_tok ? token : "", has_tok ? "\r\n" : "");
 return (n > 0 && (size_t)n < cap) ? n : -1;
}

#endif
