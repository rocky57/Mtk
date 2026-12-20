/* SPDX-License-Identifier: GPL-2.0-only */
/* Bounded RAM-only GitHub Hot-OTA engine (Option B) for PD10.
 * Downloads pd10-ota-manifest.txt and whitelisted binaries/modules from
 * https://github.com/rocky57/Mtk/releases/download/pd10-ota-latest/
 * over verified TLS (with strict GitHub redirect host whitelist), checks
 * exact byte length, streaming SHA-256, ELF magic, and kernel uname -r
 * before staging into /run/pd10/ota/. Never writes to eMMC or SD. */
#ifndef PD10_OTA_GITHUB_H
#define PD10_OTA_GITHUB_H

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#define OTA_DEFAULT_BASE_URL "https://github.com/rocky57/Mtk/releases/download/pd10-ota-latest"
#define OTA_MANIFEST_NAME    "pd10-ota-manifest.txt"
#define OTA_MAX_MANIFEST     8192U
#define OTA_MAX_REDIRECTS    3
#define OTA_MAX_ITEMS        4
#define OTA_IO_TIMEOUT_SEC   15

struct ota_sha256_ctx {
 uint32_t state[8];
 uint64_t bitlen;
 unsigned char buf[64];
 size_t buflen;
};

static uint32_t ota_rotr32(uint32_t x, unsigned n) { return (x >> n) | (x << (32U - n)); }

static void ota_sha256_transform(struct ota_sha256_ctx *c, const unsigned char blk[64]) {
 static const uint32_t k[64] = {
  0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
  0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
  0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
  0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
  0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
  0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
  0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
  0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U
 };
 uint32_t w[64], a, b, cc, d, e, f, g, h;
 for (int i = 0; i < 16; i++)
  w[i] = ((uint32_t)blk[i * 4] << 24) | ((uint32_t)blk[i * 4 + 1] << 16) |
         ((uint32_t)blk[i * 4 + 2] << 8) | (uint32_t)blk[i * 4 + 3];
 for (int i = 16; i < 64; i++) {
  uint32_t s0 = ota_rotr32(w[i - 15], 7) ^ ota_rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
  uint32_t s1 = ota_rotr32(w[i - 2], 17) ^ ota_rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
  w[i] = w[i - 16] + s0 + w[i - 7] + s1;
 }
 a = c->state[0]; b = c->state[1]; cc = c->state[2]; d = c->state[3];
 e = c->state[4]; f = c->state[5]; g = c->state[6]; h = c->state[7];
 for (int i = 0; i < 64; i++) {
  uint32_t S1 = ota_rotr32(e, 6) ^ ota_rotr32(e, 11) ^ ota_rotr32(e, 25);
  uint32_t ch = (e & f) ^ ((~e) & g);
  uint32_t t1 = h + S1 + ch + k[i] + w[i];
  uint32_t S0 = ota_rotr32(a, 2) ^ ota_rotr32(a, 13) ^ ota_rotr32(a, 22);
  uint32_t maj = (a & b) ^ (a & cc) ^ (b & cc);
  uint32_t t2 = S0 + maj;
  h = g; g = f; f = e; e = d + t1;
  d = cc; cc = b; b = a; a = t1 + t2;
 }
 c->state[0] += a; c->state[1] += b; c->state[2] += cc; c->state[3] += d;
 c->state[4] += e; c->state[5] += f; c->state[6] += g; c->state[7] += h;
}

static void ota_sha256_init(struct ota_sha256_ctx *c) {
 static const uint32_t iv[8] = {
  0x6a09e667U,0xbb67ae85U,0x3c6ef372U,0xa54ff53aU,
  0x510e527fU,0x9b05688cU,0x1f83d9abU,0x5be0cd19U
 };
 memcpy(c->state, iv, sizeof iv);
 c->bitlen = 0; c->buflen = 0;
}

static void ota_sha256_update(struct ota_sha256_ctx *c, const void *data, size_t n) {
 const unsigned char *p = (const unsigned char *)data;
 c->bitlen += (uint64_t)n * 8ULL;
 while (n > 0) {
  size_t take = 64U - c->buflen;
  if (take > n) take = n;
  memcpy(c->buf + c->buflen, p, take);
  c->buflen += take; p += take; n -= take;
  if (c->buflen == 64U) { ota_sha256_transform(c, c->buf); c->buflen = 0; }
 }
}

static void ota_sha256_final(struct ota_sha256_ctx *c, char hex_out[65]) {
 static const char hx[] = "0123456789abcdef";
 unsigned char pad = 0x80;
 uint64_t bits = c->bitlen;
 ota_sha256_update(c, &pad, 1);
 unsigned char zero[64] = {0};
 if (c->buflen > 56U) { ota_sha256_update(c, zero, 64U - c->buflen); }
 if (c->buflen < 56U) { ota_sha256_update(c, zero, 56U - c->buflen); }
 unsigned char lenb[8];
 for (int i = 0; i < 8; i++) lenb[7 - i] = (unsigned char)((bits >> (i * 8)) & 0xffU);
 memcpy(c->buf + 56, lenb, 8);
 ota_sha256_transform(c, c->buf);
 for (int i = 0; i < 8; i++) {
  uint32_t v = c->state[i];
  for (int j = 0; j < 8; j++) hex_out[i * 8 + j] = hx[(v >> (28 - j * 4)) & 0xfU];
 }
 hex_out[64] = 0;
}

static int ota_file_sha256(const char *fpath, char hex_out[65], uint64_t *size_out) {
 int fd = open(fpath, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
 if (fd < 0) return -1;
 struct stat st;
 if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0) { close(fd); return -1; }
 struct ota_sha256_ctx ctx;
 ota_sha256_init(&ctx);
 unsigned char buf[4096];
 uint64_t total = 0;
 for (;;) {
  ssize_t r = read(fd, buf, sizeof buf);
  if (r < 0 && errno == EINTR) continue;
  if (r < 0) { close(fd); return -1; }
  if (r == 0) break;
  ota_sha256_update(&ctx, buf, (size_t)r);
  total += (uint64_t)r;
 }
 close(fd);
 ota_sha256_final(&ctx, hex_out);
 if (size_out) *size_out = total;
 return 0;
}

struct ota_spec {
 const char *name;
 const char *sys_subpath;
 uint32_t max_bytes;
 mode_t mode;
 int is_kmod;
};

static const struct ota_spec *ota_lookup_spec(const char *name) {
 static const struct ota_spec specs[OTA_MAX_ITEMS] = {
  {"pd10-sgx-probe.ko", "lib/pd10/pd10-sgx-probe.ko", 524288U,  0644, 1},
  {"pd10-sgx-test",     "bin/pd10-sgx-test",          524288U,  0755, 0},
  {"nano-home",         "bin/nano-home",              3145728U, 0755, 0},
  {"nano-net",          "bin/nano-net",               2097152U, 0755, 0}
 };
 for (size_t i = 0; i < OTA_MAX_ITEMS; i++)
  if (!strcmp(name, specs[i].name)) return &specs[i];
 return NULL;
}

struct ota_entry {
 char name[32];
 uint32_t size;
 char sha256[65];
};

struct ota_manifest {
 char build[40];
 char runtime[24];
 char kernel[96];
 struct ota_entry files[OTA_MAX_ITEMS];
 size_t count;
};

static int ota_safe_token(const char *s, size_t max_len) {
 size_t n = strlen(s);
 if (!n || n > max_len) return 0;
 for (size_t i = 0; i < n; i++) {
  unsigned char c = (unsigned char)s[i];
  if (!(isalnum(c) || c == '.' || c == '_' || c == '-' || c == '+')) return 0;
 }
 return 1;
}

static int ota_hex64_ok(const char *s) {
 if (strlen(s) != 64) return 0;
 for (int i = 0; i < 64; i++) {
  char c = s[i];
  if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
 }
 return 1;
}

static int ota_copy_str(char *dst, size_t cap, const char *src) {
 size_t n = strlen(src);
 if (!cap || n >= cap) return -1;
 memcpy(dst, src, n + 1U);
 return 0;
}

static int ota_parse_manifest(const char *text, size_t len, struct ota_manifest *m) {
 memset(m, 0, sizeof *m);
 if (!text || !len || len > OTA_MAX_MANIFEST || memchr(text, 0, len)) return -1;
 const char *p = text, *end = text + len;
 int saw_header = 0;
 while (p < end) {
  const char *nl = memchr(p, '\n', (size_t)(end - p));
  size_t l = nl ? (size_t)(nl - p) : (size_t)(end - p);
  if (l > 0 && p[l - 1] == '\r') l--;
  if (l >= 256) return -1;
  char line[256];
  memcpy(line, p, l); line[l] = 0;
  p = nl ? nl + 1 : end;
  if (!l) continue;
  if (!saw_header) {
   if (strcmp(line, "PD10OTA 1") != 0) return -1;
   saw_header = 1; continue;
  }
  if (!strncmp(line, "BUILD=", 6)) {
   if (m->build[0] || !ota_safe_token(line + 6, sizeof m->build - 1)) return -1;
   if (ota_copy_str(m->build, sizeof m->build, line + 6) != 0) return -1;
  } else if (!strncmp(line, "RUNTIME=", 8)) {
   if (m->runtime[0] || !ota_safe_token(line + 8, sizeof m->runtime - 1)) return -1;
   if (ota_copy_str(m->runtime, sizeof m->runtime, line + 8) != 0) return -1;
  } else if (!strncmp(line, "KERNEL=", 7)) {
   if (m->kernel[0] || !ota_safe_token(line + 7, sizeof m->kernel - 1)) return -1;
   if (ota_copy_str(m->kernel, sizeof m->kernel, line + 7) != 0) return -1;
  } else if (!strncmp(line, "FILE ", 5)) {
   if (m->count >= OTA_MAX_ITEMS) return -1;
   char fname[32], fsha[68];
   unsigned long fsize = 0;
   int consumed = 0;
   if (sscanf(line + 5, "%31s %lu %67s%n", fname, &fsize, fsha, &consumed) != 3 ||
       line[5 + consumed] != 0) return -1;
   const struct ota_spec *sp = ota_lookup_spec(fname);
   if (!sp || fsize == 0 || fsize > sp->max_bytes || !ota_hex64_ok(fsha)) return -1;
   for (size_t i = 0; i < m->count; i++)
    if (!strcmp(m->files[i].name, fname)) return -1;
   struct ota_entry *e = &m->files[m->count++];
   if (ota_copy_str(e->name, sizeof e->name, fname) != 0) return -1;
   e->size = (uint32_t)fsize;
   memcpy(e->sha256, fsha, 65);
  } else {
   return -1;
  }
 }
 return (saw_header && m->build[0] && m->runtime[0] && m->kernel[0] && m->count > 0) ? 0 : -1;
}

static int ota_host_allowed(const char *host, int allow_local) {
 if (!host || !*host) return 0;
 if (!strcasecmp(host, "github.com") ||
     !strcasecmp(host, "raw.githubusercontent.com") ||
     !strcasecmp(host, "objects.githubusercontent.com") ||
     !strcasecmp(host, "release-assets.githubusercontent.com")) return 1;
 if (allow_local && !strcmp(host, "127.0.0.1")) return 1;
 return 0;
}

struct ota_url {
 int is_https;
 char host[128];
 char port[8];
 char uri[1024];
};

static int ota_parse_url(const char *raw, struct ota_url *u, int allow_local) {
 memset(u, 0, sizeof *u);
 if (!raw) return -1;
 const char *rest = NULL;
 if (!strncmp(raw, "https://", 8)) { u->is_https = 1; rest = raw + 8; }
 else if (allow_local && !strncmp(raw, "http://", 7)) { u->is_https = 0; rest = raw + 7; }
 else return -1;
 const char *slash = strchr(rest, '/');
 if (!slash || slash == rest) return -1;
 size_t hlen = (size_t)(slash - rest);
 if (hlen >= sizeof u->host) return -1;
 char hp[128];
 memcpy(hp, rest, hlen); hp[hlen] = 0;
 if (strchr(hp, '@')) return -1;
 char *colon = strchr(hp, ':');
 if (colon) {
  *colon++ = 0;
  if (!*colon || strlen(colon) > 5) return -1;
  unsigned long pnum = 0;
  for (char *q = colon; *q; q++) {
   if (!isdigit((unsigned char)*q)) return -1;
   pnum = pnum * 10 + (unsigned long)(*q - '0');
  }
  if (pnum < 1 || pnum > 65535) return -1;
  if (!allow_local && pnum != 443) return -1;
  snprintf(u->port, sizeof u->port, "%u", (unsigned)pnum);
 } else {
  snprintf(u->port, sizeof u->port, "%s", u->is_https ? "443" : "80");
 }
 if (!ota_host_allowed(hp, allow_local)) return -1;
 if (!u->is_https && strcmp(hp, "127.0.0.1") != 0) return -1;
 if (ota_copy_str(u->host, sizeof u->host, hp) != 0) return -1;
 size_t ulen = strlen(slash);
 if (ulen == 0 || ulen >= sizeof u->uri || strstr(slash, "..")) return -1;
 for (size_t i = 0; i < ulen; i++) {
  unsigned char c = (unsigned char)slash[i];
  if (c <= 32 || c >= 127 || c == '#') return -1;
 }
 memcpy(u->uri, slash, ulen + 1);
 return 0;
}

static int ota_tcp_connect(const char *host, const char *port) {
 struct addrinfo hint;
 memset(&hint, 0, sizeof hint);
 hint.ai_family = AF_INET;
 hint.ai_socktype = SOCK_STREAM;
 struct addrinfo *res = NULL;
 if (getaddrinfo(host, port, &hint, &res) != 0 || !res) return -1;
 int fd = -1;
 for (struct addrinfo *p = res; p; p = p->ai_next) {
#ifdef SOCK_CLOEXEC
  fd = socket(p->ai_family, p->ai_socktype | SOCK_CLOEXEC, p->ai_protocol);
#else
  fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
  if (fd >= 0) (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
  if (fd < 0) continue;
  struct timeval tv = {OTA_IO_TIMEOUT_SEC, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  if (connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
  close(fd); fd = -1;
 }
 freeaddrinfo(res);
 return fd;
}

struct ota_conn {
 int fd;
 int use_tls;
#ifndef NANO_OTA_NO_TLS
 TLS tls;
#endif
};

static int ota_conn_read(struct ota_conn *c, void *buf, size_t n) {
#ifndef NANO_OTA_NO_TLS
 if (c->use_tls) return tls_read(&c->tls, buf, n);
#endif
 for (;;) {
  ssize_t r = recv(c->fd, buf, n, 0);
  if (r < 0 && errno == EINTR) continue;
  return (int)r;
 }
}

static int ota_conn_write_all(struct ota_conn *c, const void *buf, size_t n) {
 const unsigned char *p = (const unsigned char *)buf;
 while (n > 0) {
#ifndef NANO_OTA_NO_TLS
  int w = c->use_tls ? tls_write(&c->tls, p, n) : (int)send(c->fd, p, n, 0);
#else
  int w = (int)send(c->fd, p, n, 0);
#endif
  if (w < 0 && !c->use_tls && errno == EINTR) continue;
  if (w <= 0) return -1;
  p += (size_t)w; n -= (size_t)w;
 }
 return 0;
}

static void ota_conn_close(struct ota_conn *c) {
#ifndef NANO_OTA_NO_TLS
 if (c->use_tls) tls_end(&c->tls);
#endif
 if (c->fd >= 0) close(c->fd);
 c->fd = -1; c->use_tls = 0;
}

struct ota_sink {
 int fd; /* >= 0 for file streaming, < 0 for memory buffer */
 char *mem;
 size_t mem_cap;
 size_t written;
 size_t max_bytes;
 struct ota_sha256_ctx sha;
};

static int ota_sink_write(struct ota_sink *s, const unsigned char *data, size_t n) {
 if (!n) return 0;
 if (n > s->max_bytes || s->written > s->max_bytes - n) return -1;
 ota_sha256_update(&s->sha, data, n);
 if (s->fd >= 0) {
  size_t off = 0;
  while (off < n) {
   ssize_t w = write(s->fd, data + off, n - off);
   if (w < 0 && errno == EINTR) continue;
   if (w <= 0) return -1;
   off += (size_t)w;
  }
 } else {
  if (s->written + n >= s->mem_cap) return -1;
  memcpy(s->mem + s->written, data, n);
 }
 s->written += n;
 return 0;
}

static int ota_http_fetch_once(const struct ota_url *u, struct ota_sink *sink,
                               int *http_code, char *redirect_out, size_t redirect_cap) {
 *http_code = 0;
 if (redirect_out && redirect_cap) redirect_out[0] = 0;
 struct ota_conn conn;
 memset(&conn, 0, sizeof conn);
 conn.fd = ota_tcp_connect(u->host, u->port);
 if (conn.fd < 0) return -1;
 if (u->is_https) {
#ifndef NANO_OTA_NO_TLS
  if (tls_start(&conn.tls, conn.fd, u->host, 1) != 0) { close(conn.fd); return -1; }
  conn.use_tls = 1;
#else
  close(conn.fd); return -1;
#endif
 }
 char req[1536];
 int rlen = snprintf(req, sizeof req,
  "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: NanoHome-PD10-OTA/1\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
  u->uri, u->host);
 if (rlen < 0 || (size_t)rlen >= sizeof req || ota_conn_write_all(&conn, req, (size_t)rlen) != 0) {
  ota_conn_close(&conn); return -1;
 }
 unsigned char hdr[8193];
 size_t hused = 0;
 unsigned char *hend = NULL;
 while (hused < sizeof hdr - 1 && !hend) {
  int r = ota_conn_read(&conn, hdr + hused, sizeof hdr - 1 - hused);
  if (r <= 0) break;
  hused += (size_t)r;
  hdr[hused] = 0;
  hend = (unsigned char *)strstr((char *)hdr, "\r\n\r\n");
 }
 if (!hend || hused < 12 || strncmp((char *)hdr, "HTTP/1.", 7) != 0 || hdr[8] != ' ' ||
     !isdigit(hdr[9]) || !isdigit(hdr[10]) || !isdigit(hdr[11])) {
  ota_conn_close(&conn); return -1;
 }
 int code = (hdr[9] - '0') * 100 + (hdr[10] - '0') * 10 + (hdr[11] - '0');
 *http_code = code;
 *hend = 0;
 size_t body_off = (size_t)(hend - hdr) + 4U;
 size_t body_have = hused - body_off;
 char *loc = strcasestr((char *)hdr, "\r\nLocation:");
 if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
  if (loc && redirect_out && redirect_cap) {
   loc += strlen("\r\nLocation:");
   while (*loc == ' ' || *loc == '\t') loc++;
   char *le = strstr(loc, "\r\n");
   size_t ll = le ? (size_t)(le - loc) : strlen(loc);
   if (ll > 0 && ll < redirect_cap) { memcpy(redirect_out, loc, ll); redirect_out[ll] = 0; }
  }
  ota_conn_close(&conn);
  return 1;
 }
 if (code != 200) { ota_conn_close(&conn); return -1; }
 char *te = strcasestr((char *)hdr, "\r\nTransfer-Encoding:");
 char *cl = strcasestr((char *)hdr, "\r\nContent-Length:");
 char *ce = strcasestr((char *)hdr, "\r\nContent-Encoding:");
 if (te && cl) { ota_conn_close(&conn); return -1; }
 if (ce) {
  ce += strlen("\r\nContent-Encoding:");
  while (*ce == ' ' || *ce == '\t') ce++;
  if (strncasecmp(ce, "identity", 8) != 0) { ota_conn_close(&conn); return -1; }
 }
 int chunked = 0;
 int has_cl = 0;
 size_t want_cl = 0;
 if (te) {
  te += strlen("\r\nTransfer-Encoding:");
  while (*te == ' ' || *te == '\t') te++;
  if (strncasecmp(te, "chunked", 7) != 0) { ota_conn_close(&conn); return -1; }
  chunked = 1;
 } else if (cl) {
  cl += strlen("\r\nContent-Length:");
  while (*cl == ' ' || *cl == '\t') cl++;
  char *endp = NULL;
  errno = 0;
  unsigned long v = strtoul(cl, &endp, 10);
  if (errno || endp == cl || v > sink->max_bytes) { ota_conn_close(&conn); return -1; }
  has_cl = 1; want_cl = (size_t)v;
 }
 int rc = -1;
 if (!chunked) {
  if (body_have > 0 && ota_sink_write(sink, hdr + body_off, body_have) != 0) goto out;
  unsigned char buf[8192];
  for (;;) {
   if (has_cl && sink->written >= want_cl) break;
   int r = ota_conn_read(&conn, buf, sizeof buf);
   if (r == 0) break;
   if (r < 0) goto out;
   if (ota_sink_write(sink, buf, (size_t)r) != 0) goto out;
  }
  if (has_cl && sink->written != want_cl) goto out;
  rc = 0;
 } else {
  /* Bounded incremental chunked decoder */
  unsigned char cbuf[16384];
  size_t cused = 0;
  if (body_have > sizeof cbuf) goto out;
  if (body_have > 0) { memcpy(cbuf, hdr + body_off, body_have); cused = body_have; }
  for (;;) {
   unsigned char *crlf = NULL;
   while (!(crlf = (unsigned char *)memmem(cbuf, cused, "\r\n", 2))) {
    if (cused >= sizeof cbuf) goto out;
    int r = ota_conn_read(&conn, cbuf + cused, sizeof cbuf - cused);
    if (r <= 0) goto out;
    cused += (size_t)r;
   }
   size_t hlen2 = (size_t)(crlf - cbuf);
   if (hlen2 == 0 || hlen2 > 16) goto out;
   char hstr[20];
   memcpy(hstr, cbuf, hlen2); hstr[hlen2] = 0;
   char *endp = NULL;
   errno = 0;
   unsigned long ck = strtoul(hstr, &endp, 16);
   if (errno || endp == hstr || (*endp && *endp != ';')) goto out;
   size_t consume = hlen2 + 2U;
   memmove(cbuf, cbuf + consume, cused - consume);
   cused -= consume;
   if (ck == 0) { rc = 0; break; }
   size_t left = (size_t)ck;
   while (left > 0) {
    if (cused == 0) {
     int r = ota_conn_read(&conn, cbuf, sizeof cbuf);
     if (r <= 0) goto out;
     cused = (size_t)r;
    }
    size_t take = cused < left ? cused : left;
    if (ota_sink_write(sink, cbuf, take) != 0) goto out;
    memmove(cbuf, cbuf + take, cused - take);
    cused -= take; left -= take;
   }
   while (cused < 2) {
    int r = ota_conn_read(&conn, cbuf + cused, sizeof cbuf - cused);
    if (r <= 0) goto out;
    cused += (size_t)r;
   }
   if (cbuf[0] != '\r' || cbuf[1] != '\n') goto out;
   memmove(cbuf, cbuf + 2, cused - 2);
   cused -= 2;
  }
 }
out:
 ota_conn_close(&conn);
 return rc;
}

static int ota_http_fetch(const char *start_url, struct ota_sink *sink,
                          int allow_local, char *err_out, size_t err_cap) {
 char current[1200];
 if (ota_copy_str(current, sizeof current, start_url) != 0) {
  snprintf(err_out, err_cap, "URL too long");
  return -1;
 }
 for (int hop = 0; hop <= OTA_MAX_REDIRECTS; hop++) {
  struct ota_url u;
  if (ota_parse_url(current, &u, allow_local) != 0) {
   snprintf(err_out, err_cap, "blocked URL/host");
   return -1;
  }
  ota_sha256_init(&sink->sha);
  sink->written = 0;
  if (sink->fd >= 0) {
   if (lseek(sink->fd, 0, SEEK_SET) != 0 || ftruncate(sink->fd, 0) != 0) {
    snprintf(err_out, err_cap, "tmp reset failed");
    return -1;
   }
  }
  int code = 0;
  char next_url[1200] = "";
  int rc = ota_http_fetch_once(&u, sink, &code, next_url, sizeof next_url);
  if (rc == 0) return 0;
  if (rc == 1) {
   if (!next_url[0]) { snprintf(err_out, err_cap, "empty redirect"); return -1; }
   if (hop == OTA_MAX_REDIRECTS) { snprintf(err_out, err_cap, "too many redirects"); return -1; }
   if (ota_copy_str(current, sizeof current, next_url) != 0) { snprintf(err_out, err_cap, "redirect too long"); return -1; }
   continue;
  }
  if (code) snprintf(err_out, err_cap, "HTTP %d", code);
  else snprintf(err_out, err_cap, "network/TLS error");
  return -1;
 }
 snprintf(err_out, err_cap, "redirect limit");
 return -1;
}

static int ota_ensure_dir(const char *dir) {
 struct stat st;
 if (lstat(dir, &st) == 0) return S_ISDIR(st.st_mode) ? 0 : -1;
 if (errno != ENOENT) return -1;
 if (mkdir(dir, 0755) != 0 && errno != EEXIST) return -1;
 return (lstat(dir, &st) == 0 && S_ISDIR(st.st_mode)) ? 0 : -1;
}

static int ota_run_cmd(const char *prog, char *const argv[], int timeout_sec) {
 pid_t pid = fork();
 if (pid < 0) return -1;
 if (pid == 0) {
  int devnull = open("/dev/null", O_RDWR | O_CLOEXEC);
  if (devnull >= 0) { dup2(devnull, 0); dup2(devnull, 1); dup2(devnull, 2); close(devnull); }
  alarm((unsigned)(timeout_sec > 0 ? timeout_sec : 10));
  execv(prog, argv);
  _exit(127);
 }
 int st = 0;
 while (waitpid(pid, &st, 0) < 0) { if (errno != EINTR) return -1; }
 return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}

static int ota_join2(char *out, size_t cap, const char *a, const char *b) {
 size_t la = strlen(a), lb = strlen(b);
 if (!la || la + 1U + lb >= cap) return -1;
 memcpy(out, a, la);
 out[la] = '/';
 memcpy(out + la + 1U, b, lb + 1U);
 return 0;
}

static void ota_refresh_sgx_probe_log(const char *run_dir, const char *ota_dir) {
 char test_bin[PATH_MAX], tmp[PATH_MAX], dst[PATH_MAX];
 if (ota_join2(test_bin, sizeof test_bin, ota_dir, "pd10-sgx-test") != 0 ||
     access(test_bin, X_OK) != 0)
  snprintf(test_bin, sizeof test_bin, "/bin/pd10-sgx-test");
 if (ota_join2(tmp, sizeof tmp, run_dir, "sgx-probe.ota.tmp") != 0 ||
     ota_join2(dst, sizeof dst, run_dir, "sgx-probe.txt") != 0) return;
 FILE *out = fopen(tmp, "w");
 if (!out) return;
 fputs("SGX_PROBE_DT=PRESENT\n", out);
 fputs(access("/sys/module/drm", F_OK) == 0 ? "DRM_MODULE=LOADED\n" : "DRM_MODULE=ABSENT\n", out);
 FILE *sf = fopen("/sys/bus/platform/devices/c2060000.gpu/sgx_info", "r");
 if (sf) {
  fputs("SGX_PROBE_SYSFS=PRESENT\n", out);
  char b[512]; size_t r;
  while ((r = fread(b, 1, sizeof b, sf)) > 0) fwrite(b, 1, r, out);
  fclose(sf);
 } else {
  fputs("SGX_PROBE_SYSFS=ABSENT\n", out);
 }
 fflush(out);
 if (access(test_bin, X_OK) == 0) {
  pid_t pid = fork();
  if (pid == 0) {
   dup2(fileno(out), 1); dup2(fileno(out), 2);
   alarm(6);
   char *av[] = {test_bin, NULL};
   execv(test_bin, av);
   _exit(127);
  } else if (pid > 0) {
   int st = 0;
   while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
  }
 }
 fclose(out);
 if (rename(tmp, dst) != 0) unlink(tmp);
}

static int ota_elf_magic_ok(const char *fpath) {
 int fd = open(fpath, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
 if (fd < 0) return 0;
 unsigned char m[4] = {0};
 ssize_t r = read(fd, m, 4);
 close(fd);
 return r == 4 && m[0] == 0x7f && m[1] == 'E' && m[2] == 'L' && m[3] == 'F';
}

static void ota_active_path(const char *ota_dir, const char *sys_root,
                            const struct ota_spec *sp, char *out, size_t cap) {
 if (ota_join2(out, cap, ota_dir, sp->name) == 0) {
  struct stat st;
  if (lstat(out, &st) == 0 && S_ISREG(st.st_mode)) return;
 }
 if (!strcmp(sys_root, "/")) snprintf(out, cap, "/%s", sp->sys_subpath);
 else if (ota_join2(out, cap, sys_root, sp->sys_subpath) != 0) out[0] = 0;
}

static int ota_touch_marker(const char *ota_dir, const char *name) {
 char p[PATH_MAX];
 if (ota_join2(p, sizeof p, ota_dir, name) != 0) return -1;
 int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
 if (fd < 0) return -1;
 ssize_t w = write(fd, "1\n", 2);
 int rc = close(fd);
 return (w == 2 && rc == 0) ? 0 : -1;
}

/* Executes GitHub Hot-OTA check (apply==0) or RAM apply (apply==1).
 * Writes a human-readable single-line status into status_out.
 * Returns 0 on success, -1 on failure. */
static int ota_github_run(const char *run_dir, const char *sys_root,
                          const char *base_url, int apply, int allow_local,
                          int dry_exec, char *status_out, size_t status_cap) {
 if (!base_url || !*base_url) base_url = OTA_DEFAULT_BASE_URL;
 if (!sys_root || !*sys_root) sys_root = "/";
 char manifest_url[1200];
 int mn = snprintf(manifest_url, sizeof manifest_url, "%s/%s", base_url, OTA_MANIFEST_NAME);
 if (mn < 0 || (size_t)mn >= sizeof manifest_url) {
  snprintf(status_out, status_cap, "OTA FAIL: manifest URL too long\n");
  return -1;
 }
 char manifest_buf[OTA_MAX_MANIFEST + 1];
 struct ota_sink msink;
 memset(&msink, 0, sizeof msink);
 msink.fd = -1;
 msink.mem = manifest_buf;
 msink.mem_cap = sizeof manifest_buf;
 msink.max_bytes = OTA_MAX_MANIFEST;
 char err[64] = "";
 if (ota_http_fetch(manifest_url, &msink, allow_local, err, sizeof err) != 0) {
  snprintf(status_out, status_cap, "OTA FAIL: manifest %s\n", err);
  return -1;
 }
 manifest_buf[msink.written] = 0;
 struct ota_manifest m;
 if (ota_parse_manifest(manifest_buf, msink.written, &m) != 0) {
  snprintf(status_out, status_cap, "OTA FAIL: invalid manifest format\n");
  return -1;
 }
 struct utsname un;
 char cur_kernel[96] = "unknown";
 if (uname(&un) == 0 && un.release[0]) (void)ota_copy_str(cur_kernel, sizeof cur_kernel, un.release);
 int kernel_match = (strcmp(cur_kernel, m.kernel) == 0);
 char ota_dir[PATH_MAX];
 if (ota_join2(ota_dir, sizeof ota_dir, run_dir, "ota") != 0) {
  snprintf(status_out, status_cap, "OTA FAIL: ota path too long\n");
  return -1;
 }
 size_t changed = 0;
 int need[OTA_MAX_ITEMS] = {0};
 char changed_names[128] = "";
 for (size_t i = 0; i < m.count; i++) {
  const struct ota_spec *sp = ota_lookup_spec(m.files[i].name);
  if (!sp) continue;
  char active[PATH_MAX], cur_sha[65] = "";
  ota_active_path(ota_dir, sys_root, sp, active, sizeof active);
  if (active[0] && ota_file_sha256(active, cur_sha, NULL) == 0 && strcmp(cur_sha, m.files[i].sha256) == 0)
   continue;
  need[i] = 1;
  changed++;
  if (changed_names[0]) strncat(changed_names, ",", sizeof changed_names - strlen(changed_names) - 1);
  strncat(changed_names, m.files[i].name, sizeof changed_names - strlen(changed_names) - 1);
 }
 if (!apply) {
  if (changed == 0) {
   snprintf(status_out, status_cap, "OTA UP TO DATE: %.32s (%.16s) 0/%zu changed\n",
            m.build, m.runtime, m.count);
  } else {
   snprintf(status_out, status_cap, "OTA AVAILABLE: %.32s (%.16s) %zu/%zu (%.96s) kernel=%s\n",
            m.build, m.runtime, changed, m.count, changed_names, kernel_match ? "OK" : "MISMATCH");
  }
  return 0;
 }
 if (changed == 0) {
  snprintf(status_out, status_cap, "OTA UP TO DATE: %.32s (%.16s) already active in RAM\n",
           m.build, m.runtime);
  return 0;
 }
 if (ota_ensure_dir(ota_dir) != 0) {
  snprintf(status_out, status_cap, "OTA FAIL: cannot prepare ota dir\n");
  return -1;
 }
 size_t applied = 0, skipped_kmod = 0;
 int sgx_updated = 0, home_updated = 0, net_updated = 0;
 for (size_t i = 0; i < m.count; i++) {
  if (!need[i]) continue;
  const struct ota_spec *sp = ota_lookup_spec(m.files[i].name);
  if (!sp) continue;
  if (sp->is_kmod && !kernel_match) { skipped_kmod++; continue; }
  char furl[1200], tmp_name[64], tmp[PATH_MAX], dst[PATH_MAX];
  int fn = snprintf(furl, sizeof furl, "%s/%s", base_url, sp->name);
  if (fn < 0 || (size_t)fn >= sizeof furl) {
   snprintf(status_out, status_cap, "OTA FAIL: URL too long for %.31s\n", sp->name);
   return -1;
  }
  snprintf(tmp_name, sizeof tmp_name, ".%.31s.tmp.%ld", sp->name, (long)getpid());
  if (ota_join2(tmp, sizeof tmp, ota_dir, tmp_name) != 0 ||
      ota_join2(dst, sizeof dst, ota_dir, sp->name) != 0) {
   snprintf(status_out, status_cap, "OTA FAIL: path too long for %.31s\n", sp->name);
   return -1;
  }
  (void)unlink(tmp);
  int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0) {
   snprintf(status_out, status_cap, "OTA FAIL: tmp open %s\n", sp->name);
   return -1;
  }
  struct ota_sink fsink;
  memset(&fsink, 0, sizeof fsink);
  fsink.fd = fd;
  fsink.max_bytes = sp->max_bytes;
  err[0] = 0;
  int frc = ota_http_fetch(furl, &fsink, allow_local, err, sizeof err);
  char got_sha[65] = "";
  if (frc == 0) ota_sha256_final(&fsink.sha, got_sha);
  int close_rc = close(fd);
  if (frc != 0 || close_rc != 0 || fsink.written != m.files[i].size ||
      strcmp(got_sha, m.files[i].sha256) != 0 || !ota_elf_magic_ok(tmp)) {
   unlink(tmp);
   if (frc != 0) snprintf(status_out, status_cap, "OTA FAIL: download %s (%s)\n", sp->name, err);
   else if (fsink.written != m.files[i].size) snprintf(status_out, status_cap, "OTA FAIL: size mismatch %s\n", sp->name);
   else if (strcmp(got_sha, m.files[i].sha256) != 0) snprintf(status_out, status_cap, "OTA FAIL: SHA256 mismatch %s\n", sp->name);
   else snprintf(status_out, status_cap, "OTA FAIL: invalid ELF %s\n", sp->name);
   return -1;
  }
  if (chmod(tmp, sp->mode) != 0 || rename(tmp, dst) != 0) {
   unlink(tmp);
   snprintf(status_out, status_cap, "OTA FAIL: stage %s\n", sp->name);
   return -1;
  }
  applied++;
  if (!strcmp(sp->name, "pd10-sgx-probe.ko") || !strcmp(sp->name, "pd10-sgx-test")) sgx_updated = 1;
  else if (!strcmp(sp->name, "nano-home")) home_updated = 1;
  else if (!strcmp(sp->name, "nano-net")) net_updated = 1;
 }
 if (applied == 0 && skipped_kmod > 0) {
  snprintf(status_out, status_cap, "OTA SKIPPED: %.32s kernel mismatch (%.48s != %.48s)\n",
           m.build, cur_kernel, m.kernel);
  return -1;
 }
 int sgx_reload_ok = 1;
 if (sgx_updated && !dry_exec) {
  char ko[PATH_MAX];
  if (ota_join2(ko, sizeof ko, ota_dir, "pd10-sgx-probe.ko") == 0 && access(ko, R_OK) == 0) {
   char *rm_av[] = {"/bin/busybox", "rmmod", "pd10_sgx_probe", NULL};
   (void)ota_run_cmd("/bin/busybox", rm_av, 8);
   char *in_av[] = {"/bin/busybox", "insmod", ko, NULL};
   if (ota_run_cmd("/bin/busybox", in_av, 15) != 0) sgx_reload_ok = 0;
  }
  ota_refresh_sgx_probe_log(run_dir, ota_dir);
 }
 if (home_updated) {
  (void)ota_touch_marker(ota_dir, "restart-home");
  if (!dry_exec) {
   char *ka_av[] = {"/bin/busybox", "killall", "-TERM", "nano-home", NULL};
   (void)ota_run_cmd("/bin/busybox", ka_av, 5);
  }
 }
 if (net_updated) (void)ota_touch_marker(ota_dir, "restart-net");
 snprintf(status_out, status_cap,
          "OTA OK: %.32s (%.16s) applied=%zu/%zu%s%s%s%s\n",
          m.build, m.runtime, applied, m.count,
          sgx_updated ? (sgx_reload_ok ? " sgx=reloaded" : " sgx=insmod-fail") : "",
          home_updated ? " home=restarting" : "",
          net_updated ? " net=restarting" : "",
          skipped_kmod ? " kmod=skipped-kernel-mismatch" : "");
 return sgx_reload_ok ? 0 : -1;
}

#endif
