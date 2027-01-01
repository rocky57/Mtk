/* SPDX-License-Identifier: GPL-2.0-only */
/* Minimal bounded SMB2 (2.0.2/2.1/3.0.2) + mDNS .local log uploader for PD10.
 * Uploads ONLY whitelisted non-secret RAM logs into <subpath>\boot-<id>\.
 * Supports Guest/Anonymous and NTLMv2 authentication without external binaries.
 * Never reads symlinks, configs, WPA secrets, OAuth tokens, or SMB passwords. */
#ifndef PD10_SMB_UPLOAD_H
#define PD10_SMB_UPLOAD_H

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SMB_DEFAULT_SHARE     "\\\\pliki\\Dane\\PD10\\Logs"
#define SMB_DEFAULT_OTA_SHARE "\\\\pliki\\Dane\\PD10\\OTA"
#define SMB_MAX_LARGE_LOG 262144U
#define SMB_MAX_SMALL_LOG 65536U
#define SMB_CHUNK_BYTES   8192U

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static int smb_socket(int domain, int type, int proto) {
#ifdef SOCK_CLOEXEC
 return socket(domain, type | SOCK_CLOEXEC, proto);
#else
 int fd = socket(domain, type, proto);
 if (fd >= 0) (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
 return fd;
#endif
}

struct smb_target {
 char host[128];
 char port[8];
 char share[64];
 char subpath[192];
 char canonical[256];
};

static int smb_log_entry(size_t idx, const char **name_out, size_t *max_out) {
 static const char *const large[] = {
  "kernel-boot.log", "pstore-previous.txt"
 };
 static const char *const small[] = {
  "power.txt", "power-samples.txt", "hang-watch.txt", "hang-trace.txt", "wdt-status.txt", "audio-test.txt",
  "audio-test-src2-late.txt", "audio-test-src2-settled.txt",
  "audio-test-left.txt", "audio-test-right.txt", "audio-test-mic.txt",
  "audio-hardware-test.txt", "audio-test-status.txt",
  "audio-test-result.txt", "audio-observation.txt",
  "alarm-audio.txt", "alarm-audio-status.txt",
  "spotify-auth.log", "sgx-probe.txt", "sgx-stage6.txt", "vcodec-probe.txt", "mfv-vdec.txt", "mesa-probe.txt", "media-state.txt", "media-video.log",
  "sgx-stage7.txt", "sgx-stage8.txt", "sgx-stage9.txt",
  "sgx-kms.txt", "sgx-display.txt", "sgx-queue.txt", "sgx-ta.txt", "sgx-mte.txt", "sgx-nano-home.txt", "sgx-shaders.txt", "sgx-recovery.txt",
  "sgx-performance.txt", "sgx-memory.txt", "sgx-summary.txt",
  "audio-test-matrix.txt", "audio-matrix-results.txt",
  "runtime-revision.txt", "boot-timing.txt", "stages.txt",
  "module-load.txt", "unified.txt", "unified-load.txt",
  "unified-worker.txt", "driver-status.txt",
  "usb-storage.txt", "usb-storage-worker.txt",
  "sd-stage.txt", "sd-timing.txt", "sd-health.txt", "sd-check-status.txt", "radio-result.txt",
  "radio-worker.txt", "radio-failure.txt", "radio-load.txt",
  "wmt-uart.txt", "wmt-ready", "bt-probe.txt", "gps-probe.txt", "wlan-status.txt",
  "wlan-worker.txt", "wlan-events.txt", "wlan-supplicant.txt", "wlan-first-failure.txt", "home.txt",
  "emmc-state.txt", "rtc.txt", "rtc-raw.txt", "ota-status.txt",
  "radio-local-status.txt", "radio-local.log", "yt-status.txt", "ha-status.txt", "smb-photo-status.txt"
 };
 size_t nlarge = sizeof large / sizeof *large;
 size_t nsmall = sizeof small / sizeof *small;
 /* Upload small diagnostic logs first so a large kernel-boot.log never blocks them. */
 if (idx < nsmall) { *name_out = small[idx]; *max_out = !strcmp(small[idx], "sgx-stage6.txt") ? SMB_MAX_LARGE_LOG : SMB_MAX_SMALL_LOG; return 1; }
 if (idx - nsmall < nlarge) { *name_out = large[idx - nsmall]; *max_out = SMB_MAX_LARGE_LOG; return 1; }
 return 0;
}

static void smb_zero(void *p, size_t n) {
 volatile unsigned char *v = (volatile unsigned char *)p;
 while (n--) *v++ = 0;
}

static int smb_seg_ok(const char *s, size_t len) {
 if (!len || len > 63) return 0;
 if ((len == 1 && s[0] == '.') || (len == 2 && s[0] == '.' && s[1] == '.')) return 0;
 for (size_t i = 0; i < len; i++) {
  unsigned char c = (unsigned char)s[i];
  if (c < 32 || c == 127 || strchr("\\/:*?\"<>|", (int)c)) return 0;
 }
 return 1;
}

static int smb_host_ok(const char *s, size_t len) {
 if (!len || len > 120 || s[0] == '.' || s[0] == '-' || s[len - 1] == '.' || s[len - 1] == '-') return 0;
 for (size_t i = 0; i < len; i++) {
  unsigned char c = (unsigned char)s[i];
  if (!isalnum(c) && c != '.' && c != '-') return 0;
 }
 return 1;
}

static int smb_parse_unc(const char *raw, struct smb_target *out) {
 if (!raw || !out) return 0;
 memset(out, 0, sizeof *out);
 while (*raw == ' ' || *raw == '\t') raw++;
 size_t raw_len = strlen(raw);
 while (raw_len && (raw[raw_len - 1] == ' ' || raw[raw_len - 1] == '\t' || raw[raw_len - 1] == '\\' || raw[raw_len - 1] == '/')) raw_len--;
 if (raw_len < 5 || raw_len >= sizeof out->canonical) return 0;
 char norm[256];
 for (size_t i = 0; i < raw_len; i++) {
  unsigned char c = (unsigned char)raw[i];
  if (c < 32 || c == 127) return 0;
  norm[i] = (c == '/') ? '\\' : (char)c;
 }
 norm[raw_len] = 0;
 if (norm[0] != '\\' || norm[1] != '\\' || norm[2] == '\\') return 0;
 const char *p = norm + 2;
 const char *sep = strchr(p, '\\');
 if (!sep) return 0;
 size_t hp_len = (size_t)(sep - p);
 const char *colon = memchr(p, ':', hp_len);
 if (colon) {
  size_t hlen = (size_t)(colon - p);
  size_t plen = hp_len - hlen - 1;
  if (!smb_host_ok(p, hlen) || !plen || plen > 5) return 0;
  unsigned long pv = 0;
  for (size_t i = 0; i < plen; i++) {
   if (!isdigit((unsigned char)colon[1 + i])) return 0;
   pv = pv * 10 + (unsigned long)(colon[1 + i] - '0');
  }
  if (pv < 1 || pv > 65535) return 0;
  memcpy(out->host, p, hlen);
  snprintf(out->port, sizeof out->port, "%lu", pv);
 } else {
  if (!smb_host_ok(p, hp_len)) return 0;
  memcpy(out->host, p, hp_len);
  strcpy(out->port, "445");
 }
 p = sep + 1;
 sep = strchr(p, '\\');
 size_t slen = sep ? (size_t)(sep - p) : strlen(p);
 if (!smb_seg_ok(p, slen) || slen >= sizeof out->share) return 0;
 memcpy(out->share, p, slen);
 size_t sub_used = 0;
 if (sep) {
  p = sep + 1;
  while (*p) {
   const char *next = strchr(p, '\\');
   size_t n = next ? (size_t)(next - p) : strlen(p);
   if (!smb_seg_ok(p, n)) return 0;
   if (sub_used + (sub_used ? 1 : 0) + n >= sizeof out->subpath) return 0;
   if (sub_used) out->subpath[sub_used++] = '\\';
   memcpy(out->subpath + sub_used, p, n);
   sub_used += n;
   out->subpath[sub_used] = 0;
   if (!next) break;
   p = next + 1;
  }
 }
 int wrote;
 if (strcmp(out->port, "445"))
  wrote = snprintf(out->canonical, sizeof out->canonical, "\\\\%s:%s\\%s%s%s",
   out->host, out->port, out->share, out->subpath[0] ? "\\" : "", out->subpath);
 else
  wrote = snprintf(out->canonical, sizeof out->canonical, "\\\\%s\\%s%s%s",
   out->host, out->share, out->subpath[0] ? "\\" : "", out->subpath);
 return wrote > 0 && (size_t)wrote < sizeof out->canonical;
}

static int smb_user_ok(const char *s) {
 if (!s) return 0;
 size_t n = strlen(s);
 if (n > 64) return 0;
 for (size_t i = 0; i < n; i++) {
  unsigned char c = (unsigned char)s[i];
  if (c < 32 || c == 127 || c == '\t') return 0;
 }
 return 1;
}

static void smb_boot_tag(const char *run_dir, char out[16]) {
 char p[PATH_MAX], buf[32] = "";
 strcpy(out, "unknown");
 if (snprintf(p, sizeof p, "%s/boot-id.txt", run_dir) >= (int)sizeof p) return;
 int fd = open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
 if (fd < 0) return;
 struct stat st;
 if (!fstat(fd, &st) && S_ISREG(st.st_mode)) {
  ssize_t n = read(fd, buf, sizeof buf - 1);
  if (n > 0) {
   buf[n] = 0;
   buf[strcspn(buf, "\r\n")] = 0;
   if (strlen(buf) == 8) {
    int ok = 1;
    for (int i = 0; i < 8; i++) if (!isxdigit((unsigned char)buf[i])) ok = 0;
    if (ok) memcpy(out, buf, 9);
   }
  }
 }
 close(fd);
}

/* ---- Pure-C MD4, MD5, HMAC-MD5 for NTLMv2 (RFC 1320/1321/2104) ---- */
static uint32_t smb_rol32(uint32_t x, unsigned s) { return (x << s) | (x >> (32U - s)); }
static void smb_put16(unsigned char *p, uint16_t v) { p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)(v >> 8); }
static void smb_put32(unsigned char *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (unsigned char)((v >> (8 * i)) & 0xff); }
static void smb_put64(unsigned char *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (unsigned char)((v >> (8 * i)) & 0xff); }
static uint16_t smb_get16(const unsigned char *p) { return (uint16_t)((unsigned)p[0] | ((unsigned)p[1] << 8)); }
static uint32_t smb_get32(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t smb_get64(const unsigned char *p) { return (uint64_t)smb_get32(p) | ((uint64_t)smb_get32(p + 4) << 32); }

static void smb_md4_block(uint32_t st[4], const unsigned char blk[64]) {
 uint32_t x[16], a = st[0], b = st[1], c = st[2], d = st[3];
 for (int i = 0; i < 16; i++) x[i] = smb_get32(blk + 4 * i);
 static const unsigned s1[4] = {3, 7, 11, 19}, s2[4] = {3, 5, 9, 13}, s3[4] = {3, 9, 11, 15};
 static const int r3[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
 for (int i = 0; i < 16; i++) {
  uint32_t t = smb_rol32(a + ((b & c) | (~b & d)) + x[i], s1[i & 3]);
  a = d; d = c; c = b; b = t;
 }
 for (int i = 0; i < 16; i++) {
  int k = (i & 3) * 4 + (i >> 2);
  uint32_t t = smb_rol32(a + ((b & c) | (b & d) | (c & d)) + x[k] + 0x5a827999U, s2[i & 3]);
  a = d; d = c; c = b; b = t;
 }
 for (int i = 0; i < 16; i++) {
  uint32_t t = smb_rol32(a + (b ^ c ^ d) + x[r3[i]] + 0x6ed9eba1U, s3[i & 3]);
  a = d; d = c; c = b; b = t;
 }
 st[0] += a; st[1] += b; st[2] += c; st[3] += d;
}

static void smb_md4(const unsigned char *msg, size_t len, unsigned char out[16]) {
 uint32_t st[4] = {0x67452301U, 0xefcdab89U, 0x98badcfeU, 0x10325476U};
 unsigned char blk[64];
 size_t off = 0;
 while (len - off >= 64) { smb_md4_block(st, msg + off); off += 64; }
 size_t rem = len - off;
 memset(blk, 0, sizeof blk);
 if (rem) memcpy(blk, msg + off, rem);
 blk[rem] = 0x80;
 if (rem >= 56) { smb_md4_block(st, blk); memset(blk, 0, sizeof blk); }
 smb_put64(blk + 56, (uint64_t)len * 8ULL);
 smb_md4_block(st, blk);
 for (int i = 0; i < 4; i++) smb_put32(out + 4 * i, st[i]);
 smb_zero(st, sizeof st); smb_zero(blk, sizeof blk);
}

static void smb_md5_block(uint32_t st[4], const unsigned char blk[64]) {
 static const uint32_t k[64] = {
  0xd76aa478U,0xe8c7b756U,0x242070dbU,0xc1bdceeeU,0xf57c0fafU,0x4787c62aU,0xa8304613U,0xfd469501U,
  0x698098d8U,0x8b44f7afU,0xffff5bb1U,0x895cd7beU,0x6b901122U,0xfd987193U,0xa679438eU,0x49b40821U,
  0xf61e2562U,0xc040b340U,0x265e5a51U,0xe9b6c7aaU,0xd62f105dU,0x02441453U,0xd8a1e681U,0xe7d3fbc8U,
  0x21e1cde6U,0xc33707d6U,0xf4d50d87U,0x455a14edU,0xa9e3e905U,0xfcefa3f8U,0x676f02d9U,0x8d2a4c8aU,
  0xfffa3942U,0x8771f681U,0x6d9d6122U,0xfde5380cU,0xa4beea44U,0x4bdecfa9U,0xf6bb4b60U,0xbebfbc70U,
  0x289b7ec6U,0xeaa127faU,0xd4ef3085U,0x04881d05U,0xd9d4d039U,0xe6db99e5U,0x1fa27cf8U,0xc4ac5665U,
  0xf4292244U,0x432aff97U,0xab9423a7U,0xfc93a039U,0x655b59c3U,0x8f0ccc92U,0xffeff47dU,0x85845dd1U,
  0x6fa87e4fU,0xfe2ce6e0U,0xa3014314U,0x4e0811a1U,0xf7537e82U,0xbd3af235U,0x2ad7d2bbU,0xeb86d391U
 };
 static const unsigned s[64] = {
  7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
  5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
  4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
  6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21
 };
 uint32_t m[16], a = st[0], b = st[1], c = st[2], d = st[3];
 for (int i = 0; i < 16; i++) m[i] = smb_get32(blk + 4 * i);
 for (int i = 0; i < 64; i++) {
  uint32_t f, g;
  if (i < 16) { f = (b & c) | (~b & d); g = (uint32_t)i; }
  else if (i < 32) { f = (d & b) | (~d & c); g = (uint32_t)((5 * i + 1) & 15); }
  else if (i < 48) { f = b ^ c ^ d; g = (uint32_t)((3 * i + 5) & 15); }
  else { f = c ^ (b | ~d); g = (uint32_t)((7 * i) & 15); }
  uint32_t t = d; d = c; c = b;
  b = b + smb_rol32(a + f + k[i] + m[g], s[i]);
  a = t;
 }
 st[0] += a; st[1] += b; st[2] += c; st[3] += d;
}

static void smb_md5_2(const unsigned char *p1, size_t n1, const unsigned char *p2, size_t n2, unsigned char out[16]) {
 uint32_t st[4] = {0x67452301U, 0xefcdab89U, 0x98badcfeU, 0x10325476U};
 unsigned char blk[64];
 size_t used = 0;
 const unsigned char *parts[2] = {p1, p2};
 size_t lens[2] = {n1, n2};
 for (int k = 0; k < 2; k++) {
  const unsigned char *p = parts[k];
  size_t n = lens[k], off = 0;
  while (off < n) {
   size_t take = 64 - used;
   if (take > n - off) take = n - off;
   memcpy(blk + used, p + off, take);
   used += take; off += take;
   if (used == 64) { smb_md5_block(st, blk); used = 0; }
  }
 }
 blk[used++] = 0x80;
 if (used > 56) { memset(blk + used, 0, 64 - used); smb_md5_block(st, blk); used = 0; }
 memset(blk + used, 0, 56 - used);
 smb_put64(blk + 56, (uint64_t)(n1 + n2) * 8ULL);
 smb_md5_block(st, blk);
 for (int i = 0; i < 4; i++) smb_put32(out + 4 * i, st[i]);
 smb_zero(st, sizeof st); smb_zero(blk, sizeof blk);
}

static void smb_hmac_md5(const unsigned char *key, size_t klen,
 const unsigned char *data, size_t dlen, unsigned char out[16]) {
 unsigned char kblk[64], ipad[64], opad[64], inner[16];
 memset(kblk, 0, sizeof kblk);
 if (klen > 64) smb_md5_2(key, klen, NULL, 0, kblk);
 else if (klen) memcpy(kblk, key, klen);
 for (int i = 0; i < 64; i++) { ipad[i] = kblk[i] ^ 0x36; opad[i] = kblk[i] ^ 0x5c; }
 smb_md5_2(ipad, 64, data, dlen, inner);
 smb_md5_2(opad, 64, inner, 16, out);
 smb_zero(kblk, sizeof kblk); smb_zero(ipad, sizeof ipad); smb_zero(opad, sizeof opad); smb_zero(inner, sizeof inner);
}

static size_t smb_utf16le(const char *s, unsigned char *out, size_t cap, int upper) {
 size_t used = 0;
 for (; *s && used + 2 <= cap; s++) {
  unsigned char c = (unsigned char)*s;
  if (upper && c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
  out[used++] = c;
  out[used++] = 0;
 }
 return used;
}

/* ---- mDNS A-record lookup for *.local hosts ---- */
static int smb_ends_local(const char *host) {
 size_t n = strlen(host);
 return n > 6 && !strcasecmp(host + n - 6, ".local");
}

static int smb_dns_name_read(const unsigned char *b, size_t n, size_t *at, char *out, size_t cap) {
 size_t a = *at, used = 0, end = 0;
 unsigned steps = 0;
 while (a < n && steps++ < 128) {
  unsigned l = b[a++];
  if (!l) { *at = end ? end : a; if (used) used--; out[used] = 0; return 1; }
  if ((l & 192U) == 192U) {
   if (a >= n) return 0;
   size_t off = ((l & 63U) << 8) | b[a++];
   if (off >= n) return 0;
   if (!end) end = a;
   a = off;
   continue;
  }
  if (l > 63 || l > n - a || used + l + 1 >= cap) return 0;
  for (unsigned i = 0; i < l; i++) {
   unsigned x = b[a++];
   if (x < 32 || x > 126) return 0;
   out[used++] = (char)x;
  }
  out[used++] = '.';
 }
 return 0;
}

static int smb_mdns_parse_reply(const unsigned char *b, ssize_t n, const char *host, char out_ip[16]) {
 if (n < 12 || !(b[2] & 0x80)) return 0;
 unsigned qd = ((unsigned)b[4] << 8) | b[5];
 unsigned an = (((unsigned)b[6] << 8) | b[7]) + (((unsigned)b[8] << 8) | b[9]) + (((unsigned)b[10] << 8) | b[11]);
 size_t at = 12;
 char name[256];
 if (qd > 16 || an > 128) return 0;
 for (unsigned qi = 0; qi < qd; qi++) {
  if (!smb_dns_name_read(b, (size_t)n, &at, name, sizeof name) || (size_t)n - at < 4) return 0;
  at += 4;
 }
 for (unsigned ai = 0; ai < an; ai++) {
  if (!smb_dns_name_read(b, (size_t)n, &at, name, sizeof name) || (size_t)n - at < 10) return 0;
  unsigned type = ((unsigned)b[at] << 8) | b[at + 1];
  unsigned rlen = ((unsigned)b[at + 8] << 8) | b[at + 9];
  at += 10;
  if (rlen > (size_t)n - at) return 0;
  if (type == 1 && rlen == 4 && !strcasecmp(name, host)) {
   if (inet_ntop(AF_INET, b + at, out_ip, 16)) return 1;
  }
  at += rlen;
 }
 return 0;
}

static int smb_mdns_resolve(const char *host, const char *bind_ip, char out_ip[16]) {
 unsigned char q[300];
 memset(q, 0, 12);
 q[5] = 1; /* QDCOUNT=1 */
 size_t pos = 12;
 const char *p = host;
 while (*p) {
  const char *dot = strchr(p, '.');
  size_t l = dot ? (size_t)(dot - p) : strlen(p);
  if (!l || l > 63 || pos + 1 + l + 5 >= sizeof q) return 0;
  q[pos++] = (unsigned char)l;
  memcpy(q + pos, p, l);
  pos += l;
  if (!dot) break;
  p = dot + 1;
 }
 q[pos++] = 0;
 q[pos++] = 0; q[pos++] = 1;    /* QTYPE=A */
 q[pos++] = 0x80; q[pos++] = 1; /* QCLASS=IN + QU unicast-response */

 int fd = smb_socket(AF_INET, SOCK_DGRAM, 0);
 if (fd < 0) return 0;
 struct sockaddr_in dst = {.sin_family = AF_INET, .sin_port = htons(5353)};
 inet_pton(AF_INET, "224.0.0.251", &dst.sin_addr);
 struct in_addr if_addr;
 int have_if = bind_ip && *bind_ip && inet_pton(AF_INET, bind_ip, &if_addr) == 1;
 if (have_if) {
  struct sockaddr_in me = {.sin_family = AF_INET, .sin_addr = if_addr};
  (void)bind(fd, (struct sockaddr *)&me, sizeof me);
  (void)setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &if_addr, sizeof if_addr);
 }
 /* Also join 224.0.0.251:5353 so responders that ignore QU and answer via
  * multicast (Avahi/NAS/Samba) are still received reliably. */
 int mfd = smb_socket(AF_INET, SOCK_DGRAM, 0);
 if (mfd >= 0) {
  int one = 1;
  (void)setsockopt(mfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#ifdef SO_REUSEPORT
  (void)setsockopt(mfd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
#endif
  struct sockaddr_in mbind = {.sin_family = AF_INET, .sin_port = htons(5353)};
  mbind.sin_addr.s_addr = htonl(INADDR_ANY);
  struct ip_mreq mreq;
  memset(&mreq, 0, sizeof mreq);
  mreq.imr_multiaddr = dst.sin_addr;
  mreq.imr_interface.s_addr = have_if ? if_addr.s_addr : htonl(INADDR_ANY);
  if (bind(mfd, (struct sockaddr *)&mbind, sizeof mbind) ||
      setsockopt(mfd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof mreq)) {
   close(mfd); mfd = -1;
  }
 }
 if (sendto(fd, q, pos, 0, (struct sockaddr *)&dst, sizeof dst) != (ssize_t)pos) {
  if (mfd >= 0) close(mfd);
  close(fd); return 0;
 }
 int found = 0;
 for (int i = 0; i < 10 && !found; i++) {
  if (i == 2) {
   /* Second query asks for standard multicast reply (QM) for strict responders. */
   q[pos - 2] = 0x00;
   (void)sendto(fd, q, pos, 0, (struct sockaddr *)&dst, sizeof dst);
  } else if (i == 5) {
   /* Third query retries unicast-response (QU) in case Wi-Fi dropped earlier packets. */
   q[pos - 2] = 0x80;
   (void)sendto(fd, q, pos, 0, (struct sockaddr *)&dst, sizeof dst);
  }
  struct pollfd pf[2];
  nfds_t nf = 0;
  pf[nf++] = (struct pollfd){.fd = fd, .events = POLLIN};
  if (mfd >= 0) pf[nf++] = (struct pollfd){.fd = mfd, .events = POLLIN};
  if (poll(pf, nf, 200) <= 0) continue;
  for (nfds_t k = 0; k < nf && !found; k++) {
   if (!(pf[k].revents & POLLIN)) continue;
   unsigned char b[2048];
   ssize_t n = recv(pf[k].fd, b, sizeof b, 0);
   if (smb_mdns_parse_reply(b, n, host, out_ip)) found = 1;
  }
 }
 if (mfd >= 0) close(mfd);
 close(fd);
 return found;
}

static int smb_mdns_cache_load(const char *run_dir, const char *host, char out_ip[16]) {
 if (!run_dir || !*run_dir || !host || !*host) return 0;
 char p[PATH_MAX], line[160] = "", chost[128] = "", cip[32] = "";
 if (snprintf(p, sizeof p, "%s/smb-mdns-cache.txt", run_dir) >= (int)sizeof p) return 0;
 int fd = open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
 if (fd < 0) return 0;
 struct stat st;
 ssize_t n = (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size < (off_t)sizeof line)
  ? read(fd, line, sizeof line - 1) : -1;
 close(fd);
 if (n <= 0) return 0;
 line[n] = 0;
 struct in_addr ia;
 if (sscanf(line, "%127s %31s", chost, cip) == 2 && !strcasecmp(chost, host) &&
     strlen(cip) < 16 && inet_pton(AF_INET, cip, &ia) == 1) {
  memcpy(out_ip, cip, strlen(cip) + 1);
  return 1;
 }
 return 0;
}

static void smb_mdns_cache_save(const char *run_dir, const char *host, const char *ip) {
 if (!run_dir || !*run_dir || !host || !*host || !ip || !*ip) return;
 char p[PATH_MAX], tmp[PATH_MAX], body[160];
 int bn = snprintf(body, sizeof body, "%.120s %.15s\n", host, ip);
 if (bn <= 0 || (size_t)bn >= sizeof body) return;
 if (snprintf(p, sizeof p, "%s/smb-mdns-cache.txt", run_dir) >= (int)sizeof p ||
     snprintf(tmp, sizeof tmp, "%s/.smb-mdns-cache.XXXXXX", run_dir) >= (int)sizeof tmp) return;
 int fd = mkstemp(tmp);
 if (fd < 0) return;
 int ok = fchmod(fd, 0600) == 0 && write(fd, body, (size_t)bn) == bn;
 if (close(fd)) ok = 0;
 if (!ok || rename(tmp, p)) (void)unlink(tmp);
}

static void smb_mdns_cache_clear(const char *run_dir) {
 if (!run_dir || !*run_dir) return;
 char p[PATH_MAX];
 if (snprintf(p, sizeof p, "%s/smb-mdns-cache.txt", run_dir) < (int)sizeof p) (void)unlink(p);
}

static int smb_tcp_connect(const char *run_dir, const char *host, const char *port, const char *bind_ip,
 int *dns_failed, char resolved_out[16]) {
 char resolved[16] = "";
 const char *target_host = host;
 struct in_addr ia;
 int is_ip = inet_pton(AF_INET, host, &ia) == 1;
 int used_cache = 0;
 if (dns_failed) *dns_failed = 0;
 if (resolved_out) resolved_out[0] = 0;
 if (!is_ip && smb_ends_local(host)) {
  if (smb_mdns_resolve(host, bind_ip, resolved)) {
   target_host = resolved;
   if (resolved_out) memcpy(resolved_out, resolved, 16);
  } else if (smb_mdns_cache_load(run_dir, host, resolved)) {
   target_host = resolved; used_cache = 1;
   if (resolved_out) memcpy(resolved_out, resolved, 16);
  }
 }
 struct addrinfo h = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *r = NULL;
 if (getaddrinfo(target_host, port, &h, &r)) {
  /* For bare LAN names (e.g. "pliki"), fall back to "<host>.local" mDNS and cache. */
  if (!is_ip && !strchr(host, '.')) {
   char local_name[136];
   if (snprintf(local_name, sizeof local_name, "%.120s.local", host) < (int)sizeof local_name &&
       (smb_mdns_resolve(local_name, bind_ip, resolved) ||
        (used_cache = smb_mdns_cache_load(run_dir, host, resolved)))) {
    target_host = resolved;
    if (resolved_out) memcpy(resolved_out, resolved, 16);
   }
  }
  if (target_host == host || getaddrinfo(target_host, port, &h, &r)) {
   if (dns_failed) *dns_failed = 1;
   return -1;
  }
 }
 int fd = -1;
 for (struct addrinfo *a = r; a; a = a->ai_next) {
  if (resolved_out && !resolved_out[0] && a->ai_family == AF_INET) {
   const struct sockaddr_in *sin = (const struct sockaddr_in *)a->ai_addr;
   (void)inet_ntop(AF_INET, &sin->sin_addr, resolved_out, 16);
  }
  fd = smb_socket(a->ai_family, a->ai_socktype, a->ai_protocol);
  if (fd < 0) continue;
  int flags = fcntl(fd, F_GETFL);
  fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  int x = connect(fd, a->ai_addr, a->ai_addrlen);
  if (x && errno == EINPROGRESS) {
   struct pollfd p = {.fd = fd, .events = POLLOUT};
   int err = 1; socklen_t z = sizeof err;
   if (poll(&p, 1, 4000) > 0 && !getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &z) && !err) x = 0;
  }
  if (!x) {
   fcntl(fd, F_SETFL, flags);
   int one = 1;
   (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
   struct timeval tv = {.tv_sec = 12, .tv_usec = 0};
   setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
   setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
   if (!is_ip && resolved_out && resolved_out[0]) smb_mdns_cache_save(run_dir, host, resolved_out);
   break;
  }
  close(fd); fd = -1;
 }
 freeaddrinfo(r);
 if (fd < 0 && used_cache) smb_mdns_cache_clear(run_dir);
 return fd;
}

/* ---- Minimal SMB2 client session (MS-SMB2 2.2.1.2 command codes) ---- */
#define SMB2_CMD_NEGOTIATE       0x0000U
#define SMB2_CMD_SESSION_SETUP   0x0001U
#define SMB2_CMD_LOGOFF          0x0002U
#define SMB2_CMD_TREE_CONNECT    0x0003U
#define SMB2_CMD_TREE_DISCONNECT 0x0004U
#define SMB2_CMD_CREATE          0x0005U
#define SMB2_CMD_CLOSE           0x0006U
#define SMB2_CMD_READ            0x0008U
#define SMB2_CMD_WRITE           0x0009U

struct smb2_conn {
 int fd;
 uint64_t msg_id;
 uint64_t session_id;
 uint32_t tree_id;
 uint32_t max_write;
 uint32_t last_status;
 uint16_t dialect;
 uint16_t sec_mode;
 uint16_t sess_flags;
 int last_errno;
 const char *last_op;
 size_t last_off;
 size_t last_len;
};

static int smb_io_all(int fd, void *buf, size_t n, int wr, int *err_out) {
 size_t off = 0;
 if (err_out) *err_out = 0;
 while (off < n) {
  ssize_t r = wr ? send(fd, (const char *)buf + off, n - off, MSG_NOSIGNAL)
                 : recv(fd, (char *)buf + off, n - off, 0);
  if (r < 0 && errno == EINTR) continue;
  if (r <= 0) {
   if (err_out) *err_out = (r < 0) ? errno : 0;
   return -1;
  }
  off += (size_t)r;
 }
 return 0;
}

static int smb2_rpc(struct smb2_conn *c, uint16_t cmd, const unsigned char *body, size_t blen,
 unsigned char *resp, size_t rcap, size_t *rlen, uint32_t *status_out) {
 c->last_status = 0xFFFFFFFFU;
 c->last_errno = 0;
 c->last_op = "send";
 size_t total = 64 + blen;
 size_t wire_len = 68 + blen;
 unsigned char fast[2048];
 unsigned char *wire = wire_len <= sizeof fast ? fast : malloc(wire_len);
 if (!wire) { c->last_op = "oom"; return -1; }
 memset(wire, 0, 68);
 wire[0] = 0;
 wire[1] = (unsigned char)((total >> 16) & 0xff);
 wire[2] = (unsigned char)((total >> 8) & 0xff);
 wire[3] = (unsigned char)(total & 0xff);
 wire[4] = 0xfe; wire[5] = 'S'; wire[6] = 'M'; wire[7] = 'B';
 smb_put16(wire + 8, 64);
 smb_put16(wire + 10, (cmd == SMB2_CMD_NEGOTIATE || c->dialect == 0x0202U) ? 0 : 1); /* CreditCharge */
 smb_put16(wire + 16, cmd);
 smb_put16(wire + 18, 16); /* CreditRequest */
 smb_put64(wire + 28, c->msg_id++);
 smb_put32(wire + 40, c->tree_id);
 smb_put64(wire + 44, c->session_id);
 if (blen) memcpy(wire + 68, body, blen);
 int io_rc = smb_io_all(c->fd, wire, wire_len, 1, &c->last_errno);
 if (wire != fast) free(wire);
 if (io_rc) return -1;

 for (int tries = 0; tries < 4; tries++) {
  unsigned char nb[4];
  c->last_op = "recv-hdr";
  if (smb_io_all(c->fd, nb, 4, 0, &c->last_errno)) return -1;
  size_t len = ((size_t)nb[1] << 16) | ((size_t)nb[2] << 8) | nb[3];
  if (len < 64 || len > rcap) { c->last_op = "bad-len"; return -1; }
  c->last_op = "recv-body";
  if (smb_io_all(c->fd, resp, len, 0, &c->last_errno)) return -1;
  if (resp[0] != 0xfe || resp[1] != 'S' || resp[2] != 'M' || resp[3] != 'B') {
   c->last_op = "bad-magic";
   return -1;
  }
  uint32_t st = smb_get32(resp + 8);
  if (st == 0x00000103U) continue; /* STATUS_PENDING */
  c->last_status = st;
  c->last_op = "ntstatus";
  if (rlen) *rlen = len;
  if (status_out) *status_out = st;
  return 0;
 }
 c->last_op = "pending-to";
 return -1;
}

static size_t smb_der_len(unsigned char *p, size_t n) {
 if (n < 128) { p[0] = (unsigned char)n; return 1; }
 if (n < 256) { p[0] = 0x81; p[1] = (unsigned char)n; return 2; }
 p[0] = 0x82; p[1] = (unsigned char)(n >> 8); p[2] = (unsigned char)(n & 0xff); return 3;
}

static size_t smb_der_wrap(unsigned char tag, const unsigned char *in, size_t n, unsigned char *out, size_t cap) {
 unsigned char lb[3];
 size_t ll = smb_der_len(lb, n);
 if (1 + ll + n > cap) return 0;
 out[0] = tag;
 memcpy(out + 1, lb, ll);
 memcpy(out + 1 + ll, in, n);
 return 1 + ll + n;
}

/* SPNEGO NegTokenInit wrapping NTLMSSP Type 1. */
static size_t smb_spnego_init(const unsigned char *ntlm, size_t nlen, unsigned char *out, size_t cap) {
 static const unsigned char oid_spnego[] = {0x06,0x06,0x2b,0x06,0x01,0x05,0x05,0x02};
 static const unsigned char oid_ntlm[] = {0x06,0x0a,0x2b,0x06,0x01,0x04,0x01,0x82,0x37,0x02,0x02,0x0a};
 unsigned char t1[512], t2[512], t3[512], t4[512], seq[600];
 size_t a = smb_der_wrap(0x30, oid_ntlm, sizeof oid_ntlm, t1, sizeof t1);
 size_t b = smb_der_wrap(0xa0, t1, a, t2, sizeof t2);
 size_t c = smb_der_wrap(0x04, ntlm, nlen, t3, sizeof t3);
 size_t d = smb_der_wrap(0xa2, t3, c, t4, sizeof t4);
 if (!a || !b || !c || !d || b + d > sizeof seq) return 0;
 memcpy(seq, t2, b); memcpy(seq + b, t4, d);
 size_t e = smb_der_wrap(0x30, seq, b + d, t1, sizeof t1);
 size_t f = smb_der_wrap(0xa0, t1, e, t2, sizeof t2);
 if (!e || !f || sizeof oid_spnego + f > sizeof seq) return 0;
 memcpy(seq, oid_spnego, sizeof oid_spnego); memcpy(seq + sizeof oid_spnego, t2, f);
 return smb_der_wrap(0x60, seq, sizeof oid_spnego + f, out, cap);
}

/* SPNEGO NegTokenResp wrapping NTLMSSP Type 3. */
static size_t smb_spnego_resp(const unsigned char *ntlm, size_t nlen, unsigned char *out, size_t cap) {
 unsigned char t1[1536], t2[1536], t3[1536];
 size_t a = smb_der_wrap(0x04, ntlm, nlen, t1, sizeof t1);
 size_t b = smb_der_wrap(0xa2, t1, a, t2, sizeof t2);
 size_t c = smb_der_wrap(0x30, t2, b, t3, sizeof t3);
 if (!a || !b || !c) return 0;
 return smb_der_wrap(0xa1, t3, c, out, cap);
}

static int smb2_negotiate(struct smb2_conn *c) {
 unsigned char body[42], resp[4096];
 memset(body, 0, sizeof body);
 smb_put16(body + 0, 36); /* StructureSize */
 smb_put16(body + 2, 3);  /* DialectCount */
 smb_put16(body + 4, 1);  /* SecurityMode: signing enabled */
 /* 16-byte ClientGuid */
 uint64_t t = (uint64_t)time(NULL) ^ ((uint64_t)getpid() << 32);
 smb_put64(body + 12, t);
 smb_put64(body + 20, t ^ 0x50443130534d4232ULL);
 smb_put16(body + 36, 0x0202);
 smb_put16(body + 38, 0x0210);
 smb_put16(body + 40, 0x0300);
 size_t rlen = 0; uint32_t st = 1;
 if (smb2_rpc(c, SMB2_CMD_NEGOTIATE, body, sizeof body, resp, sizeof resp, &rlen, &st) || st != 0 || rlen < 128) return -1;
 c->sec_mode = smb_get16(resp + 64 + 2);
 c->dialect = smb_get16(resp + 64 + 4);
 uint32_t mw = smb_get32(resp + 64 + 36);
 c->max_write = (mw >= 4096 && mw < SMB_CHUNK_BYTES) ? mw : SMB_CHUNK_BYTES;
 return 0;
}

static int smb2_session_setup(struct smb2_conn *c, const char *user, const char *pass) {
 unsigned char type1[32], sec[1600], body[1700], resp[4096];
 memset(type1, 0, sizeof type1);
 memcpy(type1, "NTLMSSP", 8);
 smb_put32(type1 + 8, 1); /* Type 1 */
 uint32_t flags = 0x00000001U | 0x00000004U | 0x00000200U | 0x00080000U | 0x20000000U;
 smb_put32(type1 + 12, flags);
 size_t slen = smb_spnego_init(type1, sizeof type1, sec, sizeof sec);
 if (!slen) return -1;

 memset(body, 0, 24);
 smb_put16(body + 0, 25);
 body[3] = 1; /* SecurityMode */
 smb_put16(body + 12, 64 + 24);
 smb_put16(body + 14, (uint16_t)slen);
 memcpy(body + 24, sec, slen);
 size_t rlen = 0; uint32_t st = 1;
 if (smb2_rpc(c, SMB2_CMD_SESSION_SETUP, body, 24 + slen, resp, sizeof resp, &rlen, &st)) return -1;
 c->session_id = smb_get64(resp + 40);
 if (st == 0) return 0;
 if (st != 0xC0000016U || rlen < 72) return -1;

 /* Locate NTLMSSP Type 2 challenge inside security buffer. */
 const unsigned char *ch = NULL;
 size_t ch_max = 0;
 for (size_t i = 72; i + 32 <= rlen; i++) {
  if (!memcmp(resp + i, "NTLMSSP", 8) && smb_get32(resp + i + 8) == 2U) {
   ch = resp + i; ch_max = rlen - i; break;
  }
 }
 if (!ch || ch_max < 32) return -1;
 const unsigned char *srv_chal = ch + 24;
 const unsigned char *tinfo = NULL;
 size_t tinfo_len = 0;
 if (ch_max >= 48) {
  uint16_t tl = smb_get16(ch + 40);
  uint32_t toff = smb_get32(ch + 44);
  if (tl > 0 && toff <= ch_max && tl <= ch_max - toff && tl <= 512) {
   tinfo = ch + toff; tinfo_len = tl;
  }
 }

 /* Split optional DOMAIN\user syntax for NTLMv2 UserName + DomainName. */
 char dom_s[65] = "", uname_s[65] = "";
 if (user && *user) {
  const char *bs = strchr(user, '\\');
  if (bs && bs > user && bs[1]) {
   size_t dlen = (size_t)(bs - user), ulen = strlen(bs + 1);
   if (dlen < sizeof dom_s && ulen < sizeof uname_s) {
    memcpy(dom_s, user, dlen); dom_s[dlen] = 0;
    memcpy(uname_s, bs + 1, ulen + 1);
   }
  } else {
   size_t ulen = strlen(user);
   if (ulen < sizeof uname_s) memcpy(uname_s, user, ulen + 1);
  }
 }

 /* Build NTLMSSP Type 3 (Guest/Anonymous if user empty, else NTLMv2). */
 unsigned char type3[1280], nt_resp[600], dom_u16[128], user_u16[128], host_u16[32];
 memset(type3, 0, sizeof type3);
 size_t nt_len = 0, dom_len = 0, user_len = 0;
 size_t host_len = smb_utf16le("PD10", host_u16, sizeof host_u16, 0);
 uint32_t t3_flags = flags;
 if (uname_s[0]) {
  unsigned char pw_u16[256], nthash[16], id_u16[256], resp_key[16], blob[600], proof[16];
  size_t pw_len = smb_utf16le(pass ? pass : "", pw_u16, sizeof pw_u16, 0);
  smb_md4(pw_u16, pw_len, nthash);
  size_t id_len = smb_utf16le(uname_s, id_u16, sizeof id_u16, 1);
  if (dom_s[0]) id_len += smb_utf16le(dom_s, id_u16 + id_len, sizeof id_u16 - id_len, 0);
  smb_hmac_md5(nthash, 16, id_u16, id_len, resp_key);
  smb_zero(pw_u16, sizeof pw_u16); smb_zero(nthash, sizeof nthash);

  /* NTLMv2 blob preceded by 8-byte ServerChallenge for HMAC. */
  size_t blen = 0;
  memcpy(blob + blen, srv_chal, 8); blen += 8;
  blob[blen++] = 1; blob[blen++] = 1; blob[blen++] = 0; blob[blen++] = 0;
  memset(blob + blen, 0, 4); blen += 4;
  uint64_t nt_time = ((uint64_t)time(NULL) + 11644473600ULL) * 10000000ULL;
  smb_put64(blob + blen, nt_time); blen += 8;
  uint64_t cchal = nt_time ^ ((uint64_t)getpid() << 16) ^ 0xa5c39173ULL;
  smb_put64(blob + blen, cchal); blen += 8;
  memset(blob + blen, 0, 4); blen += 4;
  if (tinfo && tinfo_len) { memcpy(blob + blen, tinfo, tinfo_len); blen += tinfo_len; }
  else { memset(blob + blen, 0, 4); blen += 4; }
  memset(blob + blen, 0, 4); blen += 4;

  smb_hmac_md5(resp_key, 16, blob, blen, proof);
  smb_zero(resp_key, sizeof resp_key);
  nt_len = 16 + (blen - 8);
  if (nt_len > sizeof nt_resp) return -1;
  memcpy(nt_resp, proof, 16);
  memcpy(nt_resp + 16, blob + 8, blen - 8);
  if (dom_s[0]) dom_len = smb_utf16le(dom_s, dom_u16, sizeof dom_u16, 0);
  user_len = smb_utf16le(uname_s, user_u16, sizeof user_u16, 0);
  smb_zero(proof, sizeof proof);
 } else {
  t3_flags |= 0x00000800U; /* NTLMSSP_NEGOTIATE_ANONYMOUS for guest/anonymous */
 }

 size_t off = 64;
 memcpy(type3, "NTLMSSP", 8);
 smb_put32(type3 + 8, 3); /* Type 3 */
 /* LmChallengeResponse: empty */
 smb_put16(type3 + 12, 0); smb_put16(type3 + 14, 0); smb_put32(type3 + 16, (uint32_t)off);
 /* NtChallengeResponse */
 smb_put16(type3 + 20, (uint16_t)nt_len); smb_put16(type3 + 22, (uint16_t)nt_len); smb_put32(type3 + 24, (uint32_t)off);
 if (nt_len) { memcpy(type3 + off, nt_resp, nt_len); off += nt_len; }
 /* DomainName */
 smb_put16(type3 + 28, (uint16_t)dom_len); smb_put16(type3 + 30, (uint16_t)dom_len); smb_put32(type3 + 32, (uint32_t)off);
 if (dom_len) { memcpy(type3 + off, dom_u16, dom_len); off += dom_len; }
 /* UserName */
 smb_put16(type3 + 36, (uint16_t)user_len); smb_put16(type3 + 38, (uint16_t)user_len); smb_put32(type3 + 40, (uint32_t)off);
 if (user_len) { memcpy(type3 + off, user_u16, user_len); off += user_len; }
 /* Workstation */
 smb_put16(type3 + 44, (uint16_t)host_len); smb_put16(type3 + 46, (uint16_t)host_len); smb_put32(type3 + 48, (uint32_t)off);
 memcpy(type3 + off, host_u16, host_len); off += host_len;
 /* EncryptedRandomSessionKey: empty */
 smb_put16(type3 + 52, 0); smb_put16(type3 + 54, 0); smb_put32(type3 + 56, (uint32_t)off);
 smb_put32(type3 + 60, t3_flags);

 slen = smb_spnego_resp(type3, off, sec, sizeof sec);
 smb_zero(type3, sizeof type3); smb_zero(nt_resp, sizeof nt_resp);
 if (!slen) return -1;
 memset(body, 0, 24);
 smb_put16(body + 0, 25);
 body[3] = 1;
 smb_put16(body + 12, 64 + 24);
 smb_put16(body + 14, (uint16_t)slen);
 memcpy(body + 24, sec, slen);
 smb_zero(sec, sizeof sec);
 if (smb2_rpc(c, SMB2_CMD_SESSION_SETUP, body, 24 + slen, resp, sizeof resp, &rlen, &st)) return -1;
 if (st == 0 && rlen >= 68) c->sess_flags = smb_get16(resp + 64 + 2);
 return st == 0 ? 0 : -1;
}

static int smb2_tree_connect(struct smb2_conn *c, const char *host, const char *share) {
 char unc[256];
 unsigned char u16[512], body[528], resp[1024];
 int n = snprintf(unc, sizeof unc, "\\\\%s\\%s", host, share);
 if (n <= 0 || (size_t)n >= sizeof unc) return -1;
 size_t ulen = smb_utf16le(unc, u16, sizeof u16, 0);
 memset(body, 0, 8);
 smb_put16(body + 0, 9);
 smb_put16(body + 4, 64 + 8);
 smb_put16(body + 6, (uint16_t)ulen);
 memcpy(body + 8, u16, ulen);
 size_t rlen = 0; uint32_t st = 1;
 if (smb2_rpc(c, SMB2_CMD_TREE_CONNECT, body, 8 + ulen, resp, sizeof resp, &rlen, &st) || st != 0) return -1;
 c->tree_id = smb_get32(resp + 36);
 return 0;
}

static int smb2_close(struct smb2_conn *c, const unsigned char fid[16]) {
 unsigned char body[24], resp[512];
 memset(body, 0, sizeof body);
 smb_put16(body + 0, 24);
 memcpy(body + 8, fid, 16);
 size_t rlen = 0; uint32_t st = 1;
 return smb2_rpc(c, SMB2_CMD_CLOSE, body, sizeof body, resp, sizeof resp, &rlen, &st) || st != 0 ? -1 : 0;
}

static int smb2_create(struct smb2_conn *c, const char *relpath, int is_dir, unsigned char fid[16]) {
 unsigned char u16[512], body[600], resp[1024];
 size_t ulen = smb_utf16le(relpath, u16, sizeof u16, 0);
 memset(body, 0, 56);
 smb_put16(body + 0, 57);  /* StructureSize */
 smb_put32(body + 4, 2);   /* ImpersonationLevel: Impersonation */
 smb_put32(body + 24, is_dir ? 0x00100081U : 0x00120196U); /* DesiredAccess */
 smb_put32(body + 28, is_dir ? 0x00000010U : 0x00000080U); /* FileAttributes */
 smb_put32(body + 32, 0x00000003U);                        /* ShareAccess: R|W */
 smb_put32(body + 36, is_dir ? 3U : 5U);                   /* OPEN_IF / OVERWRITE_IF */
 smb_put32(body + 40, is_dir ? 0x00000001U : 0x00000040U); /* DIR / NON_DIR */
 smb_put16(body + 44, 64 + 56);
 smb_put16(body + 46, (uint16_t)ulen);
 if (ulen) memcpy(body + 56, u16, ulen);
 size_t blen = 56 + (ulen ? ulen : 1);
 if (!ulen) body[56] = 0;
 size_t rlen = 0; uint32_t st = 1;
 if (smb2_rpc(c, SMB2_CMD_CREATE, body, blen, resp, sizeof resp, &rlen, &st)) return -1;
 if (st != 0 || rlen < 64 + 80) return -1;
 memcpy(fid, resp + 64 + 64, 16);
 return 0;
}

static int smb2_mkdir_p(struct smb2_conn *c, const char *dir_path) {
 char cur[256] = "";
 const char *p = dir_path;
 while (*p) {
  const char *sep = strchr(p, '\\');
  size_t n = sep ? (size_t)(sep - p) : strlen(p);
  if (n) {
   size_t used = strlen(cur);
   if (used + (used ? 1 : 0) + n >= sizeof cur) return -1;
   if (used) cur[used++] = '\\';
   memcpy(cur + used, p, n);
   cur[used + n] = 0;
   unsigned char fid[16];
   if (smb2_create(c, cur, 1, fid)) return -1;
   (void)smb2_close(c, fid);
  }
  if (!sep) break;
  p = sep + 1;
 }
 return 0;
}

static int smb2_put_file(struct smb2_conn *c, const char *remote_path, const unsigned char *data, size_t len) {
 unsigned char fid[16];
 c->last_off = 0;
 c->last_len = len;
 if (smb2_create(c, remote_path, 0, fid)) {
  if (c->last_op && !strcmp(c->last_op, "ntstatus")) c->last_op = "create";
  return -1;
 }
 unsigned char *pdu = malloc(48 + SMB_CHUNK_BYTES);
 unsigned char resp[512];
 if (!pdu) { (void)smb2_close(c, fid); c->last_op = "oom"; return -1; }
 size_t off = 0;
 int ok = 1;
 uint32_t save_st = 0;
 int save_err = 0;
 const char *save_op = "write";
 while (off < len) {
  c->last_off = off;
  size_t chunk = len - off;
  if (chunk > c->max_write) chunk = c->max_write;
  if (chunk > SMB_CHUNK_BYTES) chunk = SMB_CHUNK_BYTES;
  memset(pdu, 0, 48);
  smb_put16(pdu + 0, 49);
  smb_put16(pdu + 2, 64 + 48);
  smb_put32(pdu + 4, (uint32_t)chunk);
  smb_put64(pdu + 8, (uint64_t)off);
  memcpy(pdu + 16, fid, 16);
  memcpy(pdu + 48, data + off, chunk);
  size_t rlen = 0; uint32_t st = 1;
  if (smb2_rpc(c, SMB2_CMD_WRITE, pdu, 48 + chunk, resp, sizeof resp, &rlen, &st) || st != 0 || rlen < 72) {
   save_st = c->last_status;
   save_err = c->last_errno;
   save_op = (c->last_op && !strcmp(c->last_op, "ntstatus")) ? "write" : c->last_op;
   ok = 0; break;
  }
  uint32_t wrote = smb_get32(resp + 64 + 4);
  if (!wrote || wrote > chunk) {
   save_st = st; save_err = 0; save_op = "short";
   ok = 0; break;
  }
  off += wrote;
 }
 free(pdu);
 if (smb2_close(c, fid) && ok) {
  if (c->last_op && !strcmp(c->last_op, "ntstatus")) c->last_op = "close";
  ok = 0;
 } else if (!ok) {
  /* Preserve original WRITE failure diagnostics across cleanup smb2_close(). */
  c->last_status = save_st;
  c->last_errno = save_err;
  c->last_op = save_op;
  c->last_off = off;
  c->last_len = len;
 }
 return ok ? 0 : -1;
}

static void smb2_disconnect(struct smb2_conn *c);

static int smb2_open_read(struct smb2_conn *c, const char *relpath, unsigned char fid[16], uint64_t *size_out) {
 unsigned char u16[512], body[600], resp[1024];
 size_t ulen = smb_utf16le(relpath, u16, sizeof u16, 0);
 if (!ulen) return -1;
 memset(body, 0, 56);
 smb_put16(body + 0, 57);          /* StructureSize */
 smb_put32(body + 4, 2);           /* ImpersonationLevel: Impersonation */
 smb_put32(body + 24, 0x00120089U);/* DesiredAccess: FILE_READ_DATA|READ_ATTR|READ_CTL|SYNC */
 smb_put32(body + 28, 0x00000080U);/* FileAttributes: NORMAL */
 smb_put32(body + 32, 0x00000001U);/* ShareAccess: FILE_SHARE_READ */
 smb_put32(body + 36, 1U);         /* CreateDisposition: FILE_OPEN */
 smb_put32(body + 40, 0x00000040U);/* CreateOptions: FILE_NON_DIRECTORY_FILE */
 smb_put16(body + 44, 64 + 56);
 smb_put16(body + 46, (uint16_t)ulen);
 memcpy(body + 56, u16, ulen);
 size_t rlen = 0; uint32_t st = 1;
 if (smb2_rpc(c, SMB2_CMD_CREATE, body, 56 + ulen, resp, sizeof resp, &rlen, &st)) return -1;
 if (st != 0 || rlen < 64 + 80) return -1;
 if (size_out) *size_out = smb_get64(resp + 64 + 48); /* EndOfFile */
 memcpy(fid, resp + 64 + 64, 16);
 return 0;
}

typedef int (*smb_read_cb)(const unsigned char *data, size_t len, void *ctx);

static int smb2_get_file(struct smb2_conn *c, const char *remote_path, size_t max_bytes,
                         smb_read_cb cb, void *ctx, size_t *got_out) {
 unsigned char fid[16];
 uint64_t fsize = 0;
 if (got_out) *got_out = 0;
 c->last_off = 0;
 c->last_len = 0;
 if (smb2_open_read(c, remote_path, fid, &fsize)) {
  if (c->last_op && !strcmp(c->last_op, "ntstatus")) c->last_op = "open";
  return -1;
 }
 if (fsize > (uint64_t)max_bytes) {
  (void)smb2_close(c, fid);
  c->last_op = "too-large";
  return -1;
 }
 size_t resp_cap = 64 + 16 + SMB_CHUNK_BYTES + 256;
 unsigned char *resp = malloc(resp_cap);
 if (!resp) { (void)smb2_close(c, fid); c->last_op = "oom"; return -1; }
 unsigned char req[49];
 uint64_t off = 0;
 int ok = 1;
 uint32_t save_st = 0;
 int save_err = 0;
 const char *save_op = "read";
 while (off < fsize) {
  size_t want = (size_t)(fsize - off);
  if (want > SMB_CHUNK_BYTES) want = SMB_CHUNK_BYTES;
  memset(req, 0, sizeof req);
  smb_put16(req + 0, 49);             /* StructureSize */
  req[2] = 0;                         /* Padding */
  smb_put32(req + 4, (uint32_t)want); /* Length */
  smb_put64(req + 8, off);            /* Offset */
  memcpy(req + 16, fid, 16);          /* FileId */
  smb_put32(req + 32, 1U);            /* MinimumCount */
  size_t rlen = 0; uint32_t st = 1;
  if (smb2_rpc(c, SMB2_CMD_READ, req, sizeof req, resp, resp_cap, &rlen, &st)) {
   save_st = c->last_status; save_err = c->last_errno;
   save_op = (c->last_op && !strcmp(c->last_op, "ntstatus")) ? "read" : c->last_op;
   ok = 0; break;
  }
  if (st == 0xC0000011U) break; /* STATUS_END_OF_FILE */
  if (st != 0 || rlen < 64 + 16) {
   save_st = st; save_err = 0; save_op = "read";
   ok = 0; break;
  }
  uint8_t doff = resp[64 + 2];
  uint32_t dlen = smb_get32(resp + 64 + 4);
  if (dlen == 0) break;
  if ((size_t)doff < 64 + 16 || (size_t)doff + (size_t)dlen > rlen || off + dlen > (uint64_t)max_bytes) {
   save_st = st; save_err = 0; save_op = "bad-read";
   ok = 0; break;
  }
  if (cb && cb(resp + doff, (size_t)dlen, ctx) != 0) {
   save_st = 0; save_err = 0; save_op = "sink";
   ok = 0; break;
  }
  off += dlen;
  c->last_off = (size_t)off;
 }
 free(resp);
 (void)smb2_close(c, fid);
 if (!ok) {
  c->last_status = save_st;
  c->last_errno = save_err;
  c->last_op = save_op;
  return -1;
 }
 if (got_out) *got_out = (size_t)off;
 return 0;
}

static int smb_fetch_file(const char *run_dir, const char *bind_ip,
                          const char *unc_raw, const char *user, const char *pass,
                          const char *filename, size_t max_bytes,
                          smb_read_cb cb, void *ctx, size_t *got_out,
                          char *err_out, size_t err_cap) __attribute__((unused));
static int smb_fetch_file(const char *run_dir, const char *bind_ip,
                          const char *unc_raw, const char *user, const char *pass,
                          const char *filename, size_t max_bytes,
                          smb_read_cb cb, void *ctx, size_t *got_out,
                          char *err_out, size_t err_cap) {
 struct smb_target t;
 if (!smb_parse_unc(unc_raw, &t)) {
  if (err_out) snprintf(err_out, err_cap, "invalid SMB share");
  return -1;
 }
 if (!filename || !smb_seg_ok(filename, strlen(filename))) {
  if (err_out) snprintf(err_out, err_cap, "invalid filename");
  return -1;
 }
 char remote_path[384];
 int rn = t.subpath[0]
  ? snprintf(remote_path, sizeof remote_path, "%s\\%s", t.subpath, filename)
  : snprintf(remote_path, sizeof remote_path, "%s", filename);
 if (rn <= 0 || (size_t)rn >= sizeof remote_path) {
  if (err_out) snprintf(err_out, err_cap, "remote path too long");
  return -1;
 }
 struct smb2_conn c = {.fd = -1, .max_write = SMB_CHUNK_BYTES, .last_status = 0};
 int dns_failed = 0;
 char resolved_ip[16] = "";
 c.fd = smb_tcp_connect(run_dir, t.host, t.port, bind_ip, &dns_failed, resolved_ip);
 if (c.fd < 0) {
  if (err_out) snprintf(err_out, err_cap, dns_failed ? "SMB DNS failed" : "SMB connect failed");
  return -1;
 }
 if (smb2_negotiate(&c) || smb2_session_setup(&c, user, pass) || smb2_tree_connect(&c, t.host, t.share)) {
  uint32_t st = c.last_status;
  smb2_disconnect(&c);
  if (err_out) snprintf(err_out, err_cap, "SMB session st=%08x", st);
  return -1;
 }
 int rc = smb2_get_file(&c, remote_path, max_bytes, cb, ctx, got_out);
 uint32_t st = c.last_status;
 const char *op = c.last_op ? c.last_op : "read";
 smb2_disconnect(&c);
 if (rc != 0 && err_out) snprintf(err_out, err_cap, "SMB %s st=%08x", op, st);
 return rc;
}

static void smb2_disconnect(struct smb2_conn *c) {
 unsigned char body[4], resp[256];
 memset(body, 0, sizeof body);
 smb_put16(body + 0, 4);
 if (c->tree_id) (void)smb2_rpc(c, SMB2_CMD_TREE_DISCONNECT, body, sizeof body, resp, sizeof resp, NULL, NULL);
 if (c->session_id) (void)smb2_rpc(c, SMB2_CMD_LOGOFF, body, sizeof body, resp, sizeof resp, NULL, NULL);
 if (c->fd >= 0) { close(c->fd); c->fd = -1; }
}

/* ---- Bounded RAM log reading & signature ---- */
static ssize_t smb_read_log(const char *run_dir, const char *name, unsigned char *buf, size_t max_bytes) {
 char p[PATH_MAX];
 if (snprintf(p, sizeof p, "%s/%s", run_dir, name) >= (int)sizeof p) return -1;
 struct stat st;
 if (lstat(p, &st)) return errno == ENOENT ? -2 : -1;
 if (!S_ISREG(st.st_mode)) return -1;
 int fd = open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
 if (fd < 0) return -1;
 if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { close(fd); return -1; }
 /* Nano Home appends each new OTA session to the same log. A prefix can
  * miss the current GPU tests and make later appends invisible to SMB. */
 if (!strcmp(name, "home.txt") && st.st_size > (off_t)max_bytes &&
     lseek(fd, st.st_size - (off_t)max_bytes, SEEK_SET) < 0) {
  close(fd);
  return -1;
 }
 size_t used = 0;
 while (used < max_bytes) {
  ssize_t r = read(fd, buf + used, max_bytes - used);
  if (r < 0 && errno == EINTR) continue;
  if (r <= 0) break;
  used += (size_t)r;
 }
 close(fd);
 /* init atomically replaces the local watchdog checkpoint with a final report. */
 if (!strcmp(name, "sgx-stage6.txt")) {
  static const char checkpoint[] = "STAGE6_RUN=STARTED\n";
  size_t len = sizeof checkpoint - 1;
  if (used >= len && !memcmp(buf + used - len, checkpoint, len)) return 0;
  if ((off_t)used != st.st_size) return -1;
 }
 return (ssize_t)used;
}

static uint64_t smb_fnv1a(uint64_t h, const unsigned char *p, size_t n) {
 for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
 return h;
}

static uint64_t smb_logs_signature(const char *run_dir, int *file_count) {
 unsigned char *buf = malloc(SMB_MAX_LARGE_LOG);
 if (!buf) return 0;
 uint64_t h = 14695981039346656037ULL;
 int count = 0;
 const char *lname = NULL;
 size_t lmax = 0;
 for (size_t i = 0; smb_log_entry(i, &lname, &lmax); i++) {
  ssize_t n = smb_read_log(run_dir, lname, buf, lmax);
  if (n > 0) {
   count++;
   h = smb_fnv1a(h, (const unsigned char *)lname, strlen(lname) + 1);
   h = smb_fnv1a(h, buf, (size_t)n);
  }
 }
 free(buf);
 if (file_count) *file_count = count;
 return count ? (h ? h : 1ULL) : 0ULL;
}

/* Upload all whitelisted non-secret logs from run_dir into \\host\share\subpath\boot-<tag>\.
 * Returns 0 on success, -1 on error, and writes a secret-free status string to status_out. */
static int smb_upload_logs_from(const char *src_dir, const char *run_dir,
 const char *tag_override, const char *bind_ip,
 const char *unc_raw, const char *user, const char *pass,
 char *status_out, size_t status_cap, int *uploaded_out) {
 struct smb_target t;
 if (uploaded_out) *uploaded_out = 0;
 if (!smb_parse_unc(unc_raw, &t)) {
  snprintf(status_out, status_cap, "SMB LOGS ERROR: invalid share path\n");
  return -1;
 }
 char tag[16];
 if (tag_override && strlen(tag_override) == 8) {
  int ok = 1;
  for (int i = 0; i < 8; i++) if (!isxdigit((unsigned char)tag_override[i])) ok = 0;
  if (ok) memcpy(tag, tag_override, 9);
  else smb_boot_tag(src_dir, tag);
 } else {
  smb_boot_tag(src_dir, tag);
 }
 char remote_dir[240];
 if (t.subpath[0]) snprintf(remote_dir, sizeof remote_dir, "%s\\boot-%s", t.subpath, tag);
 else snprintf(remote_dir, sizeof remote_dir, "boot-%s", tag);

 struct smb2_conn c = {.fd = -1, .max_write = SMB_CHUNK_BYTES, .last_status = 0};
 int dns_failed = 0;
 int has_user = (user && *user) ? 1 : 0;
 char resolved_ip[16] = "";
 c.fd = smb_tcp_connect(run_dir, t.host, t.port, bind_ip, &dns_failed, resolved_ip);
 if (c.fd < 0) {
  if (dns_failed)
   snprintf(status_out, status_cap, "SMB LOGS RETRY: mDNS/DNS lookup failed (%.120s)\n", t.host);
  else
   snprintf(status_out, status_cap, "SMB LOGS RETRY: cannot connect to %.120s (%.15s:%.7s)\n",
    t.host, resolved_ip[0] ? resolved_ip : t.host, t.port);
  return -1;
 }
 if (smb2_negotiate(&c)) {
  uint32_t err = c.last_status;
  smb2_disconnect(&c);
  snprintf(status_out, status_cap, "SMB LOGS RETRY: SMB2 negotiate failed (%.100s st=%08x)\n", t.host, err);
  return -1;
 }
 if (smb2_session_setup(&c, user, pass)) {
  uint32_t err = c.last_status;
  uint16_t dial = c.dialect, sec = c.sec_mode;
  smb2_disconnect(&c);
  snprintf(status_out, status_cap, "SMB LOGS ERROR: SMB auth failed (%.80s st=%08x dial=%04x sec=%02x user=%d)\n",
   t.host, err, (unsigned)dial, (unsigned)(sec & 0xffU), has_user);
  return -1;
 }
 if (smb2_tree_connect(&c, t.host, t.share)) {
  uint32_t err = c.last_status;
  uint16_t dial = c.dialect, sec = c.sec_mode, sf = c.sess_flags;
  smb2_disconnect(&c);
  snprintf(status_out, status_cap, "SMB LOGS ERROR: share unavailable (%.60s\\%.50s st=%08x dial=%04x sec=%02x sf=%04x user=%d)\n",
   t.host, t.share, err, (unsigned)dial, (unsigned)(sec & 0xffU), (unsigned)sf, has_user);
  return -1;
 }
 if (smb2_mkdir_p(&c, remote_dir)) {
  uint32_t err = c.last_status;
  smb2_disconnect(&c);
  snprintf(status_out, status_cap, "SMB LOGS ERROR: cannot create %.160s (st=%08x)\n", remote_dir, err);
  return -1;
 }

 unsigned char *buf = malloc(SMB_MAX_LARGE_LOG);
 if (!buf) {
  smb2_disconnect(&c);
  snprintf(status_out, status_cap, "SMB LOGS ERROR: out of memory\n");
  return -1;
 }
 int count = 0, failed = 0;
 uint32_t write_err = 0;
 int write_errno = 0;
 size_t fail_off = 0, fail_len = 0;
 const char *fail_name = "", *fail_op = "?";
 const char *lname = NULL;
 size_t lmax = 0;
 for (size_t i = 0; smb_log_entry(i, &lname, &lmax); i++) {
  ssize_t n = smb_read_log(src_dir, lname, buf, lmax);
  if (n <= 0) continue;
  char rp[384];
  snprintf(rp, sizeof rp, "%s\\%s", remote_dir, lname);
  if (smb2_put_file(&c, rp, buf, (size_t)n)) {
   failed = 1; write_err = c.last_status; write_errno = c.last_errno;
   fail_name = lname; fail_op = c.last_op ? c.last_op : "?";
   fail_off = c.last_off; fail_len = c.last_len;
   break;
  }
  count++;
 }
 free(buf);
 smb2_disconnect(&c);
 if (failed) {
  snprintf(status_out, status_cap,
   "SMB LOGS RETRY: write %.40s failed at %zu/%zu (op=%.12s st=%08x err=%d after %d files)\n",
   fail_name, fail_off, fail_len, fail_op, write_err, write_errno, count);
  return -1;
 }
 if (!count) {
  snprintf(status_out, status_cap, "SMB LOGS WAIT: no RAM logs available yet\n");
  return 0;
 }
 if (uploaded_out) *uploaded_out = count;
 snprintf(status_out, status_cap, "SMB LOGS OK: %d files -> %.200s\\boot-%.15s\n", count, t.canonical, tag);
 return 0;
}

static int smb_upload_logs(const char *run_dir, const char *bind_ip,
 const char *unc_raw, const char *user, const char *pass,
 char *status_out, size_t status_cap, int *uploaded_out) {
 return smb_upload_logs_from(run_dir, run_dir, NULL, bind_ip, unc_raw, user, pass, status_out, status_cap, uploaded_out);
}

#define SMB2_CMD_QUERY_DIR 0x000eU
#define SMB_MAX_PHOTO_FILES 32
#define SMB_MAX_PHOTO_BYTES (4U * 1024U * 1024U)

static int smb_photo_ext_ok(const char *name) {
 if (!name || !name[0] || name[0] == '.') return 0;
 size_t n = strlen(name);
 if (n < 5 || n > 120) return 0;
 for (size_t i = 0; i < n; i++) {
  unsigned char c = (unsigned char)name[i];
  if (c < 32 || c == '/' || c == '\\' || c == ':' || c == '\r' || c == '\n') return 0;
 }
 const char *dot = strrchr(name, '.');
 if (!dot) return 0;
 return !strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg") ||
        !strcasecmp(dot, ".png") || !strcasecmp(dot, ".ppm");
}

static int smb2_open_dir_read(struct smb2_conn *c, const char *relpath, unsigned char fid[16]) {
 unsigned char wname[512];
 size_t wlen = (relpath && *relpath) ? smb_utf16le(relpath, wname, sizeof wname, 0) : 0;
 size_t blen = 56 + (wlen ? wlen : 1);
 unsigned char *req = calloc(1, blen);
 if (!req) return -1;
 smb_put16(req + 0, 57);
 smb_put32(req + 4, 2);           /* ImpersonationLevel */
 smb_put32(req + 24, 0x00100001U);/* FILE_LIST_DIRECTORY | SYNCHRONIZE */
 smb_put32(req + 28, 0x00000010U);/* FILE_ATTRIBUTE_DIRECTORY */
 smb_put32(req + 32, 0x00000007U);/* FILE_SHARE_READ|WRITE|DELETE */
 smb_put32(req + 36, 1U);         /* FILE_OPEN */
 smb_put32(req + 40, 0x00000001U);/* FILE_DIRECTORY_FILE */
 smb_put16(req + 44, (uint16_t)(64 + 56));
 smb_put16(req + 46, (uint16_t)wlen);
 if (wlen) memcpy(req + 56, wname, wlen);
 unsigned char resp[512]; size_t rlen = 0; uint32_t st = 1;
 int rc = smb2_rpc(c, SMB2_CMD_CREATE, req, blen, resp, sizeof resp, &rlen, &st);
 free(req);
 if (rc || st != 0 || rlen < 64 + 80) return -1;
 memcpy(fid, resp + 64 + 64, 16);
 return 0;
}

static int smb2_query_dir_images(struct smb2_conn *c, const char *dir_relpath,
                                 char names[SMB_MAX_PHOTO_FILES][128], int *count_out) {
 if (count_out) *count_out = 0;
 unsigned char fid[16];
 if (smb2_open_dir_read(c, dir_relpath, fid)) return -1;
 unsigned char req[34];
 memset(req, 0, sizeof req);
 smb_put16(req + 0, 33);         /* StructureSize */
 req[2] = 1;                     /* FileDirectoryInformation */
 req[3] = 0x01;                  /* SMB2_RESTART_SCANS */
 memcpy(req + 8, fid, 16);
 smb_put16(req + 24, 64 + 32);   /* FileNameOffset */
 smb_put16(req + 26, 2);         /* FileNameLength ("*" UTF-16LE) */
 smb_put32(req + 28, 16384U);    /* OutputBufferLength */
 req[32] = '*'; req[33] = 0;

 size_t rcap = 16384U + 256U;
 unsigned char *resp = malloc(rcap);
 if (!resp) { (void)smb2_close(c, fid); return -1; }
 size_t rlen = 0; uint32_t st = 1;
 int rc = smb2_rpc(c, SMB2_CMD_QUERY_DIR, req, sizeof req, resp, rcap, &rlen, &st);
 (void)smb2_close(c, fid);
 if (rc || (st != 0 && st != 0x80000006U) || rlen < 64 + 8) { free(resp); return -1; }
 uint16_t boff = smb_get16(resp + 64 + 2);
 uint32_t blen = smb_get32(resp + 64 + 4);
 if ((size_t)boff < 64 + 8 || (size_t)boff + (size_t)blen > rlen) { free(resp); return -1; }

 int found = 0;
 const unsigned char *buf = resp + boff;
 size_t pos = 0;
 while (pos + 64 <= (size_t)blen && found < SMB_MAX_PHOTO_FILES) {
  uint32_t next_off = smb_get32(buf + pos);
  uint32_t attrs = smb_get32(buf + pos + 56);
  uint32_t fn_len = smb_get32(buf + pos + 60);
  if (pos + 64 + fn_len <= (size_t)blen && !(attrs & 0x12U) && fn_len >= 2 && fn_len <= 240) {
   char ascii[128];
   size_t w = 0;
   int ok_ascii = 1;
   for (size_t i = 0; i + 1 < fn_len && w + 1 < sizeof ascii; i += 2) {
    uint16_t ch = smb_get16(buf + pos + 64 + i);
    if (ch < 32 || ch > 126) { ok_ascii = 0; break; }
    ascii[w++] = (char)ch;
   }
   ascii[w] = 0;
   if (ok_ascii && smb_photo_ext_ok(ascii)) {
    snprintf(names[found], 128, "%.120s", ascii);
    found++;
   }
  }
  if (next_off == 0 || pos + next_off <= pos || pos + next_off > (size_t)blen) break;
  pos += next_off;
 }
 free(resp);
 if (count_out) *count_out = found;
 return 0;
}

struct smb_fd_sink { int fd; };
static int smb_write_fd_cb(const unsigned char *data, size_t len, void *ctx) {
 struct smb_fd_sink *s = (struct smb_fd_sink *)ctx;
 size_t off = 0;
 while (off < len) {
  ssize_t w = write(s->fd, data + off, len - off);
  if (w <= 0) return -1;
  off += (size_t)w;
 }
 return 0;
}

static int smb_fetch_photo(const char *run_dir, const char *bind_ip,
                           const char *unc_raw, const char *user, const char *pass,
                           unsigned want_idx, const char *out_path,
                           char *chosen_out, size_t chosen_cap, int *total_out,
                           char *status_out, size_t status_cap) __attribute__((unused));
static int smb_fetch_photo(const char *run_dir, const char *bind_ip,
                           const char *unc_raw, const char *user, const char *pass,
                           unsigned want_idx, const char *out_path,
                           char *chosen_out, size_t chosen_cap, int *total_out,
                           char *status_out, size_t status_cap) {
 if (chosen_out && chosen_cap) chosen_out[0] = 0;
 if (total_out) *total_out = 0;
 struct smb_target t;
 if (!smb_parse_unc(unc_raw, &t)) {
  snprintf(status_out, status_cap, "SMB PHOTO ERROR: nieprawidłowa ścieżka UNC\n");
  return -1;
 }
 if (!smb_user_ok(user)) {
  snprintf(status_out, status_cap, "SMB PHOTO ERROR: nieprawidłowy użytkownik\n");
  return -1;
 }
 struct smb2_conn c;
 memset(&c, 0, sizeof c);
 char ip[16] = "";
 int dns_failed = 0;
 c.fd = smb_tcp_connect(run_dir, t.host, t.port, bind_ip, &dns_failed, ip);
 if (c.fd < 0) {
  snprintf(status_out, status_cap, dns_failed
   ? "SMB PHOTO RETRY: brak DNS dla %.64s\n"
   : "SMB PHOTO RETRY: brak połączenia z %.64s\n", t.host);
  return -1;
 }
 if (smb2_negotiate(&c) || smb2_session_setup(&c, user, pass) || smb2_tree_connect(&c, t.host, t.share)) {
  uint32_t st = c.last_status;
  smb2_disconnect(&c);
  snprintf(status_out, status_cap, "SMB PHOTO RETRY: autoryzacja/udział (st=%08x)\n", st);
  return -1;
 }
 char remote_file[384] = "";
 const char *slash = strrchr(t.subpath, '\\');
 const char *base = slash ? slash + 1 : t.subpath;
 int total = 0;
 if (t.subpath[0] && smb_photo_ext_ok(base)) {
  snprintf(remote_file, sizeof remote_file, "%s", t.subpath);
  if (chosen_out && chosen_cap) snprintf(chosen_out, chosen_cap, "%.120s", base);
  total = 1;
 } else {
  char names[SMB_MAX_PHOTO_FILES][128];
  if (smb2_query_dir_images(&c, t.subpath, names, &total) != 0) {
   uint32_t st = c.last_status;
   smb2_disconnect(&c);
   snprintf(status_out, status_cap, "SMB PHOTO RETRY: nie można odczytać katalogu (st=%08x)\n", st);
   return -1;
  }
  if (total <= 0) {
   smb2_disconnect(&c);
   snprintf(status_out, status_cap, "SMB PHOTO EMPTY: brak plików JPG/PNG/PPM w %.120s\n", t.canonical);
   return 1;
  }
  unsigned pick = want_idx % (unsigned)total;
  if (t.subpath[0]) snprintf(remote_file, sizeof remote_file, "%.240s\\%.120s", t.subpath, names[pick]);
  else snprintf(remote_file, sizeof remote_file, "%.120s", names[pick]);
  if (chosen_out && chosen_cap) snprintf(chosen_out, chosen_cap, "%.120s", names[pick]);
 }
 if (total_out) *total_out = total;

 int fd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
 if (fd < 0) {
  smb2_disconnect(&c);
  snprintf(status_out, status_cap, "SMB PHOTO ERROR: błąd zapisu tymczasowego\n");
  return -1;
 }
 struct smb_fd_sink sink = { .fd = fd };
 size_t got = 0;
 int grc = smb2_get_file(&c, remote_file, SMB_MAX_PHOTO_BYTES, smb_write_fd_cb, &sink, &got);
 close(fd);
 uint32_t st = c.last_status;
 smb2_disconnect(&c);
 if (grc != 0 || got < 16) {
  unlink(out_path);
  snprintf(status_out, status_cap, "SMB PHOTO RETRY: błąd pobierania %.48s (st=%08x)\n",
           chosen_out && chosen_out[0] ? chosen_out : remote_file, st);
  return -1;
 }
 snprintf(status_out, status_cap, "SMB PHOTO OK: %.64s (%u/%d, %zu KB)\n",
          chosen_out && chosen_out[0] ? chosen_out : "photo",
          (want_idx % (unsigned)total) + 1U, total, (got + 1023U) / 1024U);
 return 0;
}

#endif
