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
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/fs.h>
#endif

#define OTA_DEFAULT_BASE_URL     "https://github.com/rocky57/Mtk/releases/download/pd10-ota-latest"
#define OTA_MANIFEST_NAME        "pd10-ota-manifest.txt"
#define OTA_MAX_MANIFEST         8192U
#define OTA_MAX_REDIRECTS        3
#define OTA_MAX_ITEMS            14
#define OTA_IO_TIMEOUT_SEC       15
#define OTA_RECOVERY_MAX_BYTES   6291456U
#define OTA_RECOVERY_REL_SECTOR  28416U
#define OTA_RECOVERY_SECTORS     12288U
#define OTA_BOOTIMG_MAX_BYTES    6291456U
#define OTA_BOOTIMG_REL_SECTOR   16128U
#define OTA_SYSTEM_MAX_BYTES     134217728U
#define OTA_SYSTEM_REL_SECTOR    96032U
#define OTA_EMMC_RAW_SECTORS     7634944U
#define OTA_EMMC_MAX_MBR_LBA     12288U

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
 int is_lib;
};

static const struct ota_spec *ota_lookup_spec(const char *name) {
 static const struct ota_spec specs[OTA_MAX_ITEMS] = {
  {"pd10-sgx-probe.ko", "lib/pd10/pd10-sgx-probe.ko", 1048576U,  0644, 1, 0},
  {"pd10-sgx-test",     "bin/pd10-sgx-test",          524288U,   0755, 0, 0},
  {"pd10-vcodec-ctl",   "bin/pd10-vcodec-ctl",        524288U,   0755, 0, 0},
  {"pd10-mesa-smoke",   "bin/pd10-mesa-smoke",        524288U,   0755, 0, 0},
  {"pd10-video",        "bin/pd10-video",             16777216U, 0755, 0, 0},
  {"nano-home",         "bin/nano-home",              3145728U,  0755, 0, 0},
  {"nano-net",          "bin/nano-net",               2097152U,  0755, 0, 0},
  {"libdrm.so.2",       "lib/pd10-mesa/libdrm.so.2",  524288U,   0644, 0, 1},
  {"libglapi.so.0",     "lib/pd10-mesa/libglapi.so.0", 1048576U, 0644, 0, 1},
  {"libgbm.so.1",       "lib/pd10-mesa/libgbm.so.1",  524288U,   0644, 0, 1},
  {"libEGL.so.1",       "lib/pd10-mesa/libEGL.so.1",  1048576U,  0644, 0, 1},
  {"libGLESv2.so.2",    "lib/pd10-mesa/libGLESv2.so.2", 1048576U, 0644, 0, 1},
  {"sgx_dri.so",        "lib/pd10-mesa/sgx_dri.so",   16777216U, 0644, 0, 1},
  {"libpd10_sgx_winsys.so", "lib/pd10-mesa/libpd10_sgx_winsys.so", 1048576U, 0644, 0, 1}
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
 int has_recovery;
 uint32_t recovery_size;
 char recovery_sha256[65];
 int has_bootimg;
 uint32_t bootimg_size;
 char bootimg_sha256[65];
 int has_system;
 uint32_t system_size;
 char system_sha256[65];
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
       line[5 + consumed] != 0 || !ota_safe_token(fname, sizeof fname - 1) ||
       fsize == 0 || !ota_hex64_ok(fsha)) return -1;
   const struct ota_spec *sp = ota_lookup_spec(fname);
   if (!sp) continue; /* Forward-compatible: ignore new files from newer builds */
   if (fsize > sp->max_bytes) return -1;
   for (size_t i = 0; i < m->count; i++)
    if (!strcmp(m->files[i].name, fname)) return -1;
   struct ota_entry *e = &m->files[m->count++];
   if (ota_copy_str(e->name, sizeof e->name, fname) != 0) return -1;
   e->size = (uint32_t)fsize;
   memcpy(e->sha256, fsha, 65);
  } else if (!strncmp(line, "IMAGE ", 6)) {
   char iname[32], isha[68];
   unsigned long isize = 0;
   int consumed = 0;
   if (sscanf(line + 6, "%31s %lu %67s%n", iname, &isize, isha, &consumed) != 3 ||
       line[6 + consumed] != 0 || !ota_hex64_ok(isha)) return -1;
   if (strcmp(iname, "recovery.img") == 0) {
    if (m->has_recovery || isize < 4096 || isize > OTA_RECOVERY_MAX_BYTES) return -1;
    m->has_recovery = 1;
    m->recovery_size = (uint32_t)isize;
    memcpy(m->recovery_sha256, isha, 65);
   } else if (strcmp(iname, "boot.img") == 0) {
    if (m->has_bootimg || isize < 4096 || isize > OTA_BOOTIMG_MAX_BYTES) return -1;
    m->has_bootimg = 1;
    m->bootimg_size = (uint32_t)isize;
    memcpy(m->bootimg_sha256, isha, 65);
   } else if (strcmp(iname, "system.squashfs") == 0) {
    if (m->has_system || isize < 4096 || isize > OTA_SYSTEM_MAX_BYTES) return -1;
    m->has_system = 1;
    m->system_size = (uint32_t)isize;
    memcpy(m->system_sha256, isha, 65);
   } else {
    return -1;
   }
  } else {
   return -1;
  }
 }
 return (saw_header && m->build[0] && m->runtime[0] && m->kernel[0] &&
         (m->count > 0 || m->has_recovery || (m->has_bootimg && m->has_system))) ? 0 : -1;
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

static void ota_write_status_file(const char *run_dir, const char *msg);

struct ota_sink {
 int fd; /* >= 0 for file streaming, < 0 for memory buffer */
 char *mem;
 size_t mem_cap;
 size_t written;
 size_t max_bytes;
 const char *prog_run_dir;
 const char *prog_label;
 size_t prog_total;
 size_t prog_next;
 uint64_t prog_start_ms;
 uint64_t prog_last_ms;
 int write_errno;
 struct ota_sha256_ctx sha;
};

static uint64_t ota_mono_ms(void) {
 struct timespec ts;
 if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 1;
 uint64_t ms = (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
 return ms ? ms : 1;
}

static int ota_sink_write(struct ota_sink *s, const unsigned char *data, size_t n) {
 if (!n) return 0;
 if (n > s->max_bytes || s->written > s->max_bytes - n) return -1;
 ota_sha256_update(&s->sha, data, n);
 if (s->fd >= 0) {
  size_t off = 0;
  while (off < n) {
   ssize_t w = write(s->fd, data + off, n - off);
   if (w < 0 && errno == EINTR) continue;
   if (w <= 0) { s->write_errno = (w < 0 && errno) ? errno : EIO; return -1; }
   off += (size_t)w;
  }
 } else {
  if (s->written + n >= s->mem_cap) return -1;
  memcpy(s->mem + s->written, data, n);
 }
 s->written += n;
 if (s->prog_run_dir && s->prog_label) {
  uint64_t now_ms = ota_mono_ms();
  if (!s->prog_start_ms) { s->prog_start_ms = now_ms; s->prog_last_ms = now_ms; }
  if (now_ms - s->prog_last_ms >= 500 || s->written >= s->prog_next ||
      (s->prog_total && s->written >= s->prog_total)) {
   uint64_t elapsed_ms = now_ms > s->prog_start_ms ? now_ms - s->prog_start_ms : 1;
   unsigned kbps = (unsigned)((uint64_t)s->written * 1000ULL / (elapsed_ms * 1024ULL));
   unsigned w_mb = (unsigned)(s->written / 1048576U);
   unsigned w_frac = (unsigned)((s->written % 1048576U) * 100ULL / 1048576U);
   char prog[160];
   if (s->prog_total) {
    unsigned t_mb = (unsigned)(s->prog_total / 1048576U);
    unsigned t_frac = (unsigned)((s->prog_total % 1048576U) * 100ULL / 1048576U);
    snprintf(prog, sizeof prog, "OTA DOWNLOADING %.24s: %u.%02u/%u.%02u MB (%u KB/s)\n",
             s->prog_label, w_mb, w_frac, t_mb, t_frac, kbps);
   } else {
    snprintf(prog, sizeof prog, "OTA DOWNLOADING %.24s: %u.%02u MB (%u KB/s)\n",
             s->prog_label, w_mb, w_frac, kbps);
   }
   ota_write_status_file(s->prog_run_dir, prog);
   s->prog_last_ms = now_ms;
   s->prog_next = s->written + 262144U;
  }
 }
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
  sink->write_errno = 0;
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
  if (code == 200) {
   if (sink->write_errno == ENOSPC) snprintf(err_out, err_cap, "tmpfs/disk full (ENOSPC)");
   else if (sink->write_errno) snprintf(err_out, err_cap, "write error (%d)", sink->write_errno);
   else snprintf(err_out, err_cap, "download interrupted (%zu B)", sink->written);
  } else if (code) snprintf(err_out, err_cap, "HTTP %d", code);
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

static int ota_stage_path(const char *ota_dir, const struct ota_spec *sp,
                          char *out, size_t cap) {
 if (sp->is_lib) {
  char lib_dir[PATH_MAX];
  if (ota_join2(lib_dir, sizeof lib_dir, ota_dir, "lib") != 0) return -1;
  return ota_join2(out, cap, lib_dir, sp->name);
 }
 return ota_join2(out, cap, ota_dir, sp->name);
}

static void ota_active_path(const char *ota_dir, const char *sys_root,
                            const struct ota_spec *sp, char *out, size_t cap) {
 if (ota_stage_path(ota_dir, sp, out, cap) == 0) {
  struct stat st;
  if (lstat(out, &st) == 0 && S_ISREG(st.st_mode)) return;
 }
 char emmc_active[PATH_MAX];
 if (!strcmp(sys_root, "/") &&
     ota_stage_path("/var/lib/pd10-ota/active", sp, emmc_active, sizeof emmc_active) == 0) {
  struct stat st;
  if (stat(emmc_active, &st) == 0 && S_ISREG(st.st_mode)) {
   if (ota_copy_str(out, cap, emmc_active) == 0) return;
  }
 }
 if (!strcmp(sys_root, "/")) snprintf(out, cap, "/%s", sp->sys_subpath);
 else if (ota_join2(out, cap, sys_root, sp->sys_subpath) != 0) out[0] = 0;
}

static int ota_copy_file_atomic(const char *src, const char *dst, mode_t mode) {
 char tmp[PATH_MAX];
 if (snprintf(tmp, sizeof tmp, "%s.tmp.%ld", dst, (long)getpid()) >= (int)sizeof tmp) return -1;
 int sfd = open(src, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
 if (sfd < 0) return -1;
 (void)unlink(tmp);
 int dfd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
 if (dfd < 0) { close(sfd); return -1; }
 unsigned char buf[16384];
 int ok = 1;
 for (;;) {
  ssize_t r = read(sfd, buf, sizeof buf);
  if (r < 0 && errno == EINTR) continue;
  if (r < 0) { ok = 0; break; }
  if (r == 0) break;
  size_t off = 0;
  while (off < (size_t)r) {
   ssize_t w = write(dfd, buf + off, (size_t)r - off);
   if (w < 0 && errno == EINTR) continue;
   if (w <= 0) { ok = 0; break; }
   off += (size_t)w;
  }
  if (!ok) break;
 }
 close(sfd);
 if (ok && (fchmod(dfd, mode) != 0 || fsync(dfd) != 0)) ok = 0;
 if (close(dfd) != 0) ok = 0;
 if (!ok || rename(tmp, dst) != 0) { (void)unlink(tmp); return -1; }
 return 0;
}

static int ota_touch_marker(const char *ota_dir, const char *name);

/* Persist verified Delta-OTA items into an inactive eMMC slot (slot-a/slot-b)
 * with atomic symlink flip and a pending marker for emmc/init auto-rollback.
 * Returns 1 if persisted to eMMC, 0 if eMMC state is unavailable/read-only. */
static int ota_persist_emmc_slot(const char *ota_dir, const char *persist_root,
                                 const struct ota_manifest *m, const char *cur_kernel) {
 if (!persist_root || !*persist_root) return 0;
 struct stat st;
 if (stat(persist_root, &st) != 0 || !S_ISDIR(st.st_mode) || access(persist_root, W_OK) != 0)
  return 0;
 char active_link[PATH_MAX], prev_link[PATH_MAX], cur_target[64] = "";
 if (ota_join2(active_link, sizeof active_link, persist_root, "active") != 0 ||
     ota_join2(prev_link, sizeof prev_link, persist_root, "prev") != 0)
  return 0;
 ssize_t rl = readlink(active_link, cur_target, sizeof cur_target - 1);
 if (rl > 0) cur_target[rl] = 0;
 const char *next_slot = !strcmp(cur_target, "slot-a") ? "slot-b" : "slot-a";
 char slot_dir[PATH_MAX], slot_lib[PATH_MAX];
 if (ota_join2(slot_dir, sizeof slot_dir, persist_root, next_slot) != 0 ||
     ota_join2(slot_lib, sizeof slot_lib, slot_dir, "lib") != 0)
  return 0;
 if (ota_ensure_dir(slot_dir) != 0 || ota_ensure_dir(slot_lib) != 0) return 0;

 /* Seed next_slot with any previously active files so partial updates stay cumulative. */
 static const char *const all_names[OTA_MAX_ITEMS] = {
  "pd10-sgx-probe.ko", "pd10-sgx-test", "pd10-vcodec-ctl", "pd10-mesa-smoke", "pd10-video", "nano-home", "nano-net",
  "libdrm.so.2", "libglapi.so.0", "libgbm.so.1", "libEGL.so.1", "libGLESv2.so.2", "sgx_dri.so", "libpd10_sgx_winsys.so"
 };
 for (size_t i = 0; i < OTA_MAX_ITEMS; i++) {
  const struct ota_spec *sp = ota_lookup_spec(all_names[i]);
  if (!sp) continue;
  char src[PATH_MAX], dst[PATH_MAX];
  if (ota_stage_path(ota_dir, sp, src, sizeof src) == 0 && access(src, R_OK) == 0) {
   if (ota_stage_path(slot_dir, sp, dst, sizeof dst) != 0 ||
       ota_copy_file_atomic(src, dst, sp->mode) != 0) return 0;
  } else if (cur_target[0]) {
   char old_dir[PATH_MAX];
   if (ota_join2(old_dir, sizeof old_dir, persist_root, cur_target) == 0 &&
       ota_stage_path(old_dir, sp, src, sizeof src) == 0 && access(src, R_OK) == 0) {
    if (ota_stage_path(slot_dir, sp, dst, sizeof dst) != 0 ||
        ota_copy_file_atomic(src, dst, sp->mode) != 0) return 0;
   }
  }
 }
 char kpath[PATH_MAX], bpath[PATH_MAX];
 if (ota_join2(kpath, sizeof kpath, slot_dir, "kernel.txt") == 0) {
  int fd = open(kpath, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
  if (fd >= 0) {
   size_t kl = strlen(cur_kernel);
   if (write(fd, cur_kernel, kl) == (ssize_t)kl && write(fd, "\n", 1) == 1) {
    (void)fsync(fd);
   }
   close(fd);
  }
 }
 if (ota_join2(bpath, sizeof bpath, slot_dir, "build.txt") == 0) {
  int fd = open(bpath, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
  if (fd >= 0) {
   size_t bl = strlen(m->build);
   if (write(fd, m->build, bl) == (ssize_t)bl && write(fd, "\n", 1) == 1) {
    (void)fsync(fd);
   }
   close(fd);
  }
 }
 if (cur_target[0] && (!strcmp(cur_target, "slot-a") || !strcmp(cur_target, "slot-b"))) {
  char ptmp[PATH_MAX];
  if (ota_join2(ptmp, sizeof ptmp, persist_root, ".prev.tmp") == 0) {
   (void)unlink(ptmp);
   if (symlink(cur_target, ptmp) == 0) (void)rename(ptmp, prev_link);
  }
 }
 char atmp[PATH_MAX];
 if (ota_join2(atmp, sizeof atmp, persist_root, ".active.tmp") != 0) return 0;
 (void)unlink(atmp);
 if (symlink(next_slot, atmp) != 0 || rename(atmp, active_link) != 0) {
  (void)unlink(atmp);
  return 0;
 }
 char tpath[PATH_MAX];
 if (ota_join2(tpath, sizeof tpath, persist_root, "tries") == 0) {
  int fd = open(tpath, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
  if (fd >= 0) { if (write(fd, "0\n", 2) == 2) (void)fsync(fd); close(fd); }
 }
 (void)ota_touch_marker(persist_root, "pending");
 return 1;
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

static void ota_update_build_tag(const char *run_dir, const char *build) {
 char dst[PATH_MAX], tmp[PATH_MAX], body[64];
 if (!build || !*build) return;
 if (ota_join2(dst, sizeof dst, run_dir, "build-tag.txt") != 0 ||
     ota_join2(tmp, sizeof tmp, run_dir, ".build-tag.ota.tmp") != 0) return;
 int n = snprintf(body, sizeof body, "%.32s (RAM)\n", build);
 if (n <= 0 || (size_t)n >= sizeof body) return;
 int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
 if (fd < 0) return;
 ssize_t w = write(fd, body, (size_t)n);
 int rc = close(fd);
 if (w != n || rc != 0 || rename(tmp, dst) != 0) (void)unlink(tmp);
}

struct ota_source {
 int is_smb;
 const char *base_url;
 int allow_local;
 const char *run_dir;
 const char *bind_ip;
 const char *smb_unc;
 const char *smb_user;
 const char *smb_pass;
};

#ifdef PD10_SMB_UPLOAD_H
static int ota_smb_sink_cb(const unsigned char *data, size_t len, void *ctx) {
 return ota_sink_write((struct ota_sink *)ctx, data, len);
}
#endif

static int ota_source_fetch(const struct ota_source *src, const char *filename,
                            struct ota_sink *sink, char *err, size_t err_cap) {
 if (src->is_smb) {
#ifdef PD10_SMB_UPLOAD_H
  ota_sha256_init(&sink->sha);
  sink->written = 0;
  sink->write_errno = 0;
  return smb_fetch_file(src->run_dir, src->bind_ip, src->smb_unc,
                        src->smb_user, src->smb_pass, filename,
                        sink->max_bytes, ota_smb_sink_cb, sink, NULL,
                        err, err_cap);
#else
  snprintf(err, err_cap, "SMB OTA disabled");
  return -1;
#endif
 }
 char url[1200];
 int n = snprintf(url, sizeof url, "%s/%s", src->base_url, filename);
 if (n < 0 || (size_t)n >= sizeof url) {
  snprintf(err, err_cap, "URL too long");
  return -1;
 }
 return ota_http_fetch(url, sink, src->allow_local, err, err_cap);
}

static int ota_run_with_source(const char *run_dir, const char *sys_root,
                               const char *persist_root,
                               const struct ota_source *src, int apply,
                               int dry_exec, char *status_out, size_t status_cap) {
 if (!sys_root || !*sys_root) sys_root = "/";
 char manifest_buf[OTA_MAX_MANIFEST + 1];
 struct ota_sink msink;
 memset(&msink, 0, sizeof msink);
 msink.fd = -1;
 msink.mem = manifest_buf;
 msink.mem_cap = sizeof manifest_buf;
 msink.max_bytes = OTA_MAX_MANIFEST;
 char err[64] = "";
 if (ota_source_fetch(src, OTA_MANIFEST_NAME, &msink, err, sizeof err) != 0) {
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
 char ota_dir[PATH_MAX], ota_lib[PATH_MAX];
 if (ota_join2(ota_dir, sizeof ota_dir, run_dir, "ota") != 0 ||
     ota_join2(ota_lib, sizeof ota_lib, ota_dir, "lib") != 0) {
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
   snprintf(status_out, status_cap, "OTA UP TO DATE: %.32s (%.16s) 0/%zu changed%s\n",
            m.build, m.runtime, m.count, m.has_recovery ? " +recovery.img" : "");
  } else {
   snprintf(status_out, status_cap, "OTA AVAILABLE: %.32s (%.16s) %zu/%zu (%.80s) kernel=%s%s\n",
            m.build, m.runtime, changed, m.count, changed_names, kernel_match ? "OK" : "MISMATCH",
            m.has_recovery ? " +recovery.img" : "");
  }
  return 0;
 }
 if (changed == 0) {
  snprintf(status_out, status_cap, "OTA UP TO DATE: %.32s (%.16s) already active in RAM\n",
           m.build, m.runtime);
  return 0;
 }
 if (ota_ensure_dir(ota_dir) != 0 || ota_ensure_dir(ota_lib) != 0) {
  snprintf(status_out, status_cap, "OTA FAIL: cannot prepare ota dir\n");
  return -1;
 }
 size_t applied = 0, skipped_kmod = 0;
 int sgx_updated = 0, home_updated = 0, net_updated = 0, mesa_updated = 0;
 for (size_t i = 0; i < m.count; i++) {
  if (!need[i]) continue;
  const struct ota_spec *sp = ota_lookup_spec(m.files[i].name);
  if (!sp) continue;
  if (sp->is_kmod && !kernel_match) { skipped_kmod++; continue; }
  char tmp_name[64], tmp[PATH_MAX], dst[PATH_MAX];
  snprintf(tmp_name, sizeof tmp_name, ".%.31s.tmp.%ld", sp->name, (long)getpid());
  if (ota_join2(tmp, sizeof tmp, sp->is_lib ? ota_lib : ota_dir, tmp_name) != 0 ||
      ota_stage_path(ota_dir, sp, dst, sizeof dst) != 0) {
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
  fsink.prog_run_dir = run_dir;
  fsink.prog_label = sp->name;
  fsink.prog_total = m.files[i].size;
  err[0] = 0;
  int frc = ota_source_fetch(src, sp->name, &fsink, err, sizeof err);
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
  else if (sp->is_lib) { mesa_updated = 1; home_updated = 1; }
 }
 if (applied == 0 && skipped_kmod > 0) {
  snprintf(status_out, status_cap, "OTA SKIPPED: %.32s kernel mismatch (%.48s != %.48s)\n",
           m.build, cur_kernel, m.kernel);
  return -1;
 }
 int persisted = 0;
 if (applied > 0 && persist_root && *persist_root)
  persisted = ota_persist_emmc_slot(ota_dir, persist_root, &m, cur_kernel);
 int sgx_reload_ok = 1, sgx_needs_rec = 0;
 if (sgx_updated && !dry_exec) {
  char ko[PATH_MAX];
  if (ota_join2(ko, sizeof ko, ota_dir, "pd10-sgx-probe.ko") == 0 && access(ko, R_OK) == 0) {
   char *rm_av[] = {"/bin/busybox", "rmmod", "pd10_sgx_probe", NULL};
   if (access("/sys/module/pd10_sgx_probe", F_OK) == 0 &&
       ota_run_cmd("/bin/busybox", rm_av, 8) != 0) {
    sgx_needs_rec = 1;
   } else {
    char *in_av[] = {"/bin/busybox", "insmod", ko, NULL};
    if (ota_run_cmd("/bin/busybox", in_av, 15) != 0) sgx_reload_ok = 0;
   }
  }
  if (!sgx_needs_rec) ota_refresh_sgx_probe_log(run_dir, ota_dir);
 }
 if (home_updated) {
  (void)ota_touch_marker(ota_dir, "restart-home");
  if (!dry_exec) {
   char *ka_av[] = {"/bin/busybox", "killall", "-TERM", "nano-home", NULL};
   (void)ota_run_cmd("/bin/busybox", ka_av, 5);
  }
 }
 if (net_updated) (void)ota_touch_marker(ota_dir, "restart-net");
 if (applied > 0 && sgx_reload_ok) ota_update_build_tag(run_dir, m.build);
 snprintf(status_out, status_cap,
          "OTA OK: %.32s (%.16s) applied=%zu/%zu%s%s%s%s%s%s\n",
          m.build, m.runtime, applied, m.count,
          persisted ? " emmc=slot" : "",
          mesa_updated ? " mesa=updated" : "",
          sgx_updated ? (sgx_needs_rec ? " sgx=use-recovery-ota" : sgx_reload_ok ? " sgx=reloaded" : " sgx=insmod-fail") : "",
          home_updated ? " home=restarting" : "",
          net_updated ? " net=restarting" : "",
          skipped_kmod ? " kmod=skipped-kernel-mismatch" : "");
 return sgx_reload_ok ? 0 : -1;
}

/* Executes GitHub Hot-OTA check (apply==0) or RAM/eMMC apply (apply==1).
 * Writes a human-readable single-line status into status_out.
 * Returns 0 on success, -1 on failure. */
static int ota_github_run(const char *run_dir, const char *sys_root,
                          const char *base_url, int apply, int allow_local,
                          int dry_exec, char *status_out, size_t status_cap) {
 struct ota_source src;
 memset(&src, 0, sizeof src);
 src.is_smb = 0;
 src.base_url = (base_url && *base_url) ? base_url : OTA_DEFAULT_BASE_URL;
 src.allow_local = allow_local;
 const char *persist = (!sys_root || !strcmp(sys_root, "/")) ? "/var/lib/pd10-ota" : NULL;
 return ota_run_with_source(run_dir, sys_root, persist, &src, apply, dry_exec, status_out, status_cap);
}

#ifdef PD10_SMB_UPLOAD_H
static int ota_smb_run(const char *run_dir, const char *sys_root,
                       const char *persist_root, const char *bind_ip,
                       const char *unc_raw, const char *user, const char *pass,
                       int apply, int dry_exec,
                       char *status_out, size_t status_cap) {
 struct ota_source src;
 memset(&src, 0, sizeof src);
 src.is_smb = 1;
 src.run_dir = run_dir;
 src.bind_ip = bind_ip;
 src.smb_unc = (unc_raw && *unc_raw) ? unc_raw : SMB_DEFAULT_OTA_SHARE;
 src.smb_user = user;
 src.smb_pass = pass;
 return ota_run_with_source(run_dir, sys_root, persist_root, &src, apply, dry_exec, status_out, status_cap);
}
#endif

static uint32_t ota_le32(const unsigned char *p) {
 return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int ota_pread_all(int fd, void *buf, size_t n, uint64_t off) {
 unsigned char *p = (unsigned char *)buf;
 size_t done = 0;
 while (done < n) {
  ssize_t r = pread(fd, p + done, n - done, (off_t)(off + done));
  if (r < 0 && errno == EINTR) continue;
  if (r <= 0) return -1;
  done += (size_t)r;
 }
 return 0;
}

static int ota_pwrite_all(int fd, const void *buf, size_t n, uint64_t off) {
 const unsigned char *p = (const unsigned char *)buf;
 size_t done = 0;
 while (done < n) {
  ssize_t w = pwrite(fd, p + done, n - done, (off_t)(off + done));
  if (w < 0 && errno == EINTR) continue;
  if (w <= 0) return -1;
  done += (size_t)w;
 }
 return 0;
}

/* Validates Android+MTK Recovery boot image header and structure (exact match to
 * boot_format.py:parse). Rejects ROOTFS/BOOTIMG so only RECOVERY images pass.
 * When exact_size > 0, requires exact byte-length match. */
static int ota_validate_recovery_fd(int fd, uint64_t base_off, uint32_t exact_size,
                                    char *reason, size_t rcap) {
 unsigned char hdr[2048], mtk[560];
 if (ota_pread_all(fd, hdr, sizeof hdr, base_off) != 0) {
  snprintf(reason, rcap, "header read failed"); return -1;
 }
 if (memcmp(hdr, "ANDROID!", 8) != 0) {
  snprintf(reason, rcap, "bad ANDROID! magic"); return -1;
 }
 uint32_t ks = ota_le32(hdr + 8), ka = ota_le32(hdr + 12);
 uint32_t rs = ota_le32(hdr + 16), ra = ota_le32(hdr + 20);
 uint32_t ss = ota_le32(hdr + 24), sa = ota_le32(hdr + 28);
 uint32_t ta = ota_le32(hdr + 32), pg = ota_le32(hdr + 36);
 uint32_t dt = ota_le32(hdr + 40), un = ota_le32(hdr + 44);
 if (ka != 0x10008000U || ra != 0x11000000U || sa != 0x10f00000U ||
     ta != 0x10000100U || pg != 2048U || ss != 0U || dt != 0U || un != 0U) {
  snprintf(reason, rcap, "unexpected PD10 boot layout"); return -1;
 }
 if (ks < 552U || rs < 512U || ks > OTA_RECOVERY_MAX_BYTES || rs > OTA_RECOVERY_MAX_BYTES) {
  snprintf(reason, rcap, "invalid kernel/ramdisk size"); return -1;
 }
 uint64_t kpad = ((uint64_t)ks + pg - 1ULL) / pg * pg;
 uint64_t rpad = ((uint64_t)rs + pg - 1ULL) / pg * pg;
 uint64_t rp = (uint64_t)pg + kpad;
 uint64_t total = rp + rpad;
 if (total > OTA_RECOVERY_MAX_BYTES || (exact_size && total != exact_size)) {
  snprintf(reason, rcap, "size/layout mismatch"); return -1;
 }
 /* Verify MTK KERNEL header + ARM zImage magic */
 if (ota_pread_all(fd, mtk, sizeof mtk, base_off + pg) != 0) {
  snprintf(reason, rcap, "kernel header read failed"); return -1;
 }
 if (mtk[0] != 0x88 || mtk[1] != 0x16 || mtk[2] != 0x88 || mtk[3] != 0x58 ||
     ota_le32(mtk + 4) != ks - 512U || memcmp(mtk + 8, "KERNEL\0", 7) != 0) {
  snprintf(reason, rcap, "bad MTK KERNEL header"); return -1;
 }
 if (mtk[512 + 36] != 0x18 || mtk[512 + 37] != 0x28 ||
     mtk[512 + 38] != 0x6f || mtk[512 + 39] != 0x01) {
  snprintf(reason, rcap, "bad ARM zImage magic"); return -1;
 }
 /* Verify MTK RECOVERY ramdisk header (strictly rejects ROOTFS/BOOTIMG!) */
 if (ota_pread_all(fd, mtk, 512, base_off + rp) != 0) {
  snprintf(reason, rcap, "ramdisk header read failed"); return -1;
 }
 if (mtk[0] != 0x88 || mtk[1] != 0x16 || mtk[2] != 0x88 || mtk[3] != 0x58 ||
     ota_le32(mtk + 4) != rs - 512U || memcmp(mtk + 8, "RECOVERY\0", 9) != 0) {
  snprintf(reason, rcap, "bad MTK RECOVERY header"); return -1;
 }
 return 0;
}

static int ota_read_emmc_layout(const char *layout_path, uint32_t *mbr_lba_out) {
 int fd = open(layout_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
 if (fd < 0) return -1;
 char b[512];
 ssize_t r = read(fd, b, sizeof b - 1);
 close(fd);
 if (r <= 0) return -1;
 b[r] = 0;
 unsigned valid = 0, raw_sec = 0, boot_b = 0, rpmb_b = 0;
 unsigned gp0 = 1, gp1 = 1, gp2 = 1, gp3 = 1, mbr = 0, upart = 1, gen = 0;
 int n = sscanf(b, "valid=%u raw_sectors=%u boot_bytes=%u rpmb_bytes=%u "
                   "gp0_mult=%u gp1_mult=%u gp2_mult=%u gp3_mult=%u "
                   "mbr_lba=%u user_partition=%u generation=%u",
                &valid, &raw_sec, &boot_b, &rpmb_b, &gp0, &gp1, &gp2, &gp3,
                &mbr, &upart, &gen);
 if (n < 10 || valid != 1 || raw_sec != OTA_EMMC_RAW_SECTORS || !boot_b ||
     gp0 || gp1 || gp2 || gp3 || upart != 0 || mbr > OTA_EMMC_MAX_MBR_LBA)
  return -1;
 *mbr_lba_out = (uint32_t)mbr;
 return 0;
}

static int ota_find_emmc_block_dev(char *dev_out, size_t cap) {
 DIR *d = opendir("/sys/block");
 if (!d) return -1;
 struct dirent *ent;
 int found = 0;
 while ((ent = readdir(d)) != NULL) {
  if (strncmp(ent->d_name, "mmcblk", 6) != 0) continue;
  if (strstr(ent->d_name, "boot") || strstr(ent->d_name, "rpmb")) continue;
  char sys_p[PATH_MAX], type_p[PATH_MAX], resolved[PATH_MAX], tbuf[32];
  if (ota_join2(sys_p, sizeof sys_p, "/sys/block", ent->d_name) != 0) continue;
  if (ota_join2(type_p, sizeof type_p, sys_p, "device/type") != 0) continue;
  int fd = open(type_p, O_RDONLY | O_CLOEXEC);
  if (fd < 0) continue;
  ssize_t r = read(fd, tbuf, sizeof tbuf - 1);
  close(fd);
  if (r <= 0) continue;
  tbuf[r] = 0;
  if (strncmp(tbuf, "MMC", 3) != 0) continue;
  if (!realpath(sys_p, resolved) || !strstr(resolved, "/c1220000.mmc/")) continue;
  if (ota_join2(dev_out, cap, "/dev", ent->d_name) == 0) { found = 1; break; }
 }
 closedir(d);
 return found ? 0 : -1;
}

static int ota_write_sysfs_token(const char *fpath, const char *token) {
 int fd = open(fpath, O_WRONLY | O_TRUNC | O_NOFOLLOW | O_CLOEXEC);
 if (fd < 0) return -1;
 size_t len = strlen(token);
 ssize_t w = write(fd, token, len);
 int rc = close(fd);
 return (w == (ssize_t)len && rc == 0) ? 0 : -1;
}

static int ota_hash_range_fd(int fd, uint64_t off, uint32_t size, char hex_out[65],
                             const char *run_dir, const char *build_label) {
 struct ota_sha256_ctx ctx;
 ota_sha256_init(&ctx);
 unsigned char buf[16384];
 uint32_t done = 0, next_report = 0;
 while (done < size) {
  size_t take = size - done;
  if (take > sizeof buf) take = sizeof buf;
  if (ota_pread_all(fd, buf, take, off + done) != 0) return -1;
  ota_sha256_update(&ctx, buf, take);
  done += (uint32_t)take;
  if (run_dir && build_label && (done >= next_report || done == size)) {
   char prog[128];
   snprintf(prog, sizeof prog, "OTA RECOVERY VERIFYING: %u/%u KiB (%.32s)...\n",
            done / 1024U, size / 1024U, build_label);
   ota_write_status_file(run_dir, prog);
   next_report = done + 524288U;
  }
 }
 ota_sha256_final(&ctx, hex_out);
 return 0;
}

static void ota_write_status_file(const char *run_dir, const char *msg) {
 char tmp[PATH_MAX], dst[PATH_MAX];
 if (ota_join2(tmp, sizeof tmp, run_dir, "ota-status.tmp") != 0 ||
     ota_join2(dst, sizeof dst, run_dir, "ota-status.txt") != 0) return;
 int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
 if (fd < 0) return;
 size_t n = strlen(msg), off = 0;
 int ok = 1;
 while (off < n) {
  ssize_t w = write(fd, msg + off, n - off);
  if (w < 0 && errno == EINTR) continue;
  if (w <= 0) { ok = 0; break; }
  off += (size_t)w;
 }
 if (close(fd) != 0) ok = 0;
 if (!ok || rename(tmp, dst) != 0) (void)unlink(tmp);
}

/* Option A: 5-stage verified OTA flash of ONLY the 6 MiB RECOVERY partition
 * from GitHub Release pd10-ota-latest/recovery.img with full readback SHA-256. */
static int ota_flash_recovery_with_source(const char *run_dir,
                                          const struct ota_source *src,
                                          const char *emmc_dev_override,
                                          const char *layout_override,
                                          const char *unlock_override,
                                          char *status_out, size_t status_cap) {
 const char *layout_path = (layout_override && *layout_override)
  ? layout_override : "/sys/bus/platform/devices/c1220000.mmc/emmc_layout";
 const char *unlock_path = (unlock_override && *unlock_override)
  ? unlock_override : "/sys/bus/platform/devices/c1220000.mmc/ota_recovery_unlock";
 char emmc_dev[PATH_MAX];
 if (emmc_dev_override && *emmc_dev_override) {
  if (ota_copy_str(emmc_dev, sizeof emmc_dev, emmc_dev_override) != 0) {
   snprintf(status_out, status_cap, "OTA RECOVERY FAIL: eMMC path too long\n");
   return -1;
  }
 } else if (ota_find_emmc_block_dev(emmc_dev, sizeof emmc_dev) != 0) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: eMMC c1220000.mmc block device not found\n");
  return -1;
 }
 /* Stage 1: verify EXT_CSD geometry and compute exact RECOVERY byte offset. */
 uint32_t mbr_lba = 0;
 if (ota_read_emmc_layout(layout_path, &mbr_lba) != 0) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: invalid or missing eMMC EXT_CSD layout\n");
  return -1;
 }
 uint64_t rec_off = ((uint64_t)mbr_lba + OTA_RECOVERY_REL_SECTOR) * 512ULL;

 /* Stage 2: download & parse manifest, requiring IMAGE recovery.img. */
 char manifest_buf[OTA_MAX_MANIFEST + 1];
 struct ota_sink msink;
 memset(&msink, 0, sizeof msink);
 msink.fd = -1;
 msink.mem = manifest_buf;
 msink.mem_cap = sizeof manifest_buf;
 msink.max_bytes = OTA_MAX_MANIFEST;
 char err[64] = "";
 if (ota_source_fetch(src, OTA_MANIFEST_NAME, &msink, err, sizeof err) != 0) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: manifest %s\n", err);
  return -1;
 }
 manifest_buf[msink.written] = 0;
 struct ota_manifest m;
 if (ota_parse_manifest(manifest_buf, msink.written, &m) != 0 || !m.has_recovery) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: manifest missing recovery.img\n");
  return -1;
 }

 /* Stage 3 (Double-Lock): verify live on-disk RECOVERY header (<10 ms) BEFORE unlock! */
 ota_write_status_file(run_dir, "OTA RECOVERY RUNNING: checking on-disk RECOVERY header...\n");
 int ro_fd = open(emmc_dev, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
 if (ro_fd < 0) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: cannot open eMMC read-only\n");
  return -1;
 }
 char why[64] = "";
 if (ota_validate_recovery_fd(ro_fd, rec_off, 0, why, sizeof why) != 0) {
  close(ro_fd);
  snprintf(status_out, status_cap, "OTA RECOVERY REFUSED: on-disk check failed (%s)\n", why);
  return -1;
 }
 unsigned char disk_hdr[608];
 int have_disk_hdr = (ota_pread_all(ro_fd, disk_hdr, sizeof disk_hdr, rec_off) == 0);
 close(ro_fd);

 /* Stage 4: download recovery.img to RAM tmp, verify SHA-256 + Android/MTK headers. */
 char ota_dir[PATH_MAX], tmp_name[64], tmp[PATH_MAX];
 if (ota_join2(ota_dir, sizeof ota_dir, run_dir, "ota") != 0 || ota_ensure_dir(ota_dir) != 0) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: cannot prepare ota dir\n");
  return -1;
 }
 snprintf(tmp_name, sizeof tmp_name, ".recovery.tmp.%ld", (long)getpid());
 if (ota_join2(tmp, sizeof tmp, ota_dir, tmp_name) != 0) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: tmp path too long\n");
  return -1;
 }
 (void)unlink(tmp);
 int tfd = open(tmp, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
 if (tfd < 0) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: tmp open failed\n");
  return -1;
 }
 ota_write_status_file(run_dir, src->is_smb
  ? "OTA RECOVERY RUNNING: downloading recovery.img from SMB LAN...\n"
  : "OTA RECOVERY RUNNING: downloading recovery.img from GitHub...\n");
 struct ota_sink fsink;
 memset(&fsink, 0, sizeof fsink);
 fsink.fd = tfd;
 fsink.max_bytes = OTA_RECOVERY_MAX_BYTES;
 fsink.prog_run_dir = run_dir;
 fsink.prog_label = m.build;
 fsink.prog_total = m.recovery_size;
 fsink.prog_next = 262144U;
 err[0] = 0;
 int frc = ota_source_fetch(src, "recovery.img", &fsink, err, sizeof err);
 char got_sha[65] = "";
 if (frc == 0) ota_sha256_final(&fsink.sha, got_sha);
 if (frc != 0 || fsink.written != m.recovery_size || strcmp(got_sha, m.recovery_sha256) != 0) {
  close(tfd); (void)unlink(tmp);
  if (frc != 0) snprintf(status_out, status_cap, "OTA RECOVERY FAIL: download (%s)\n", err);
  else if (fsink.written != m.recovery_size) snprintf(status_out, status_cap, "OTA RECOVERY FAIL: size mismatch\n");
  else snprintf(status_out, status_cap, "OTA RECOVERY FAIL: SHA256 mismatch\n");
  return -1;
 }
 why[0] = 0;
 if (ota_validate_recovery_fd(tfd, 0, m.recovery_size, why, sizeof why) != 0) {
  close(tfd); (void)unlink(tmp);
  snprintf(status_out, status_cap, "OTA RECOVERY REFUSED: invalid image (%s)\n", why);
  return -1;
 }
 /* Fast idempotence check: compare Android boot header (sizes + 20B SHA1 at +576). */
 unsigned char new_hdr[608];
 int sha1_nonzero = 0;
 if (have_disk_hdr && ota_pread_all(tfd, new_hdr, sizeof new_hdr, 0) == 0) {
  for (int i = 576; i < 596; i++) if (new_hdr[i]) { sha1_nonzero = 1; break; }
  if (sha1_nonzero && memcmp(disk_hdr, new_hdr, sizeof new_hdr) == 0) {
   close(tfd); (void)unlink(tmp);
   snprintf(status_out, status_cap, "OTA RECOVERY UP TO DATE: %.32s (%.16s) already in eMMC\n",
            m.build, m.runtime);
   return 0;
  }
 }

 /* Stage 5: unlock kernel RECOVERY gate -> write 512B aligned -> lock -> readback SHA-256! */
 if (ota_write_sysfs_token(unlock_path, "UNLOCK-RECOVERY-OTA\n") != 0) {
  close(tfd); (void)unlink(tmp);
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: kernel write gate unlock rejected\n");
  return -1;
 }
 int wfd = -1, write_ok = 0;
#ifdef __linux__
 int is_blk = 0;
 struct stat dst_st;
 if (lstat(emmc_dev, &dst_st) == 0 && S_ISBLK(dst_st.st_mode)) is_blk = 1;
 if (is_blk) {
  int ctl = open(emmc_dev, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (ctl >= 0) { int ro_zero = 0; (void)ioctl(ctl, BLKROSET, &ro_zero); close(ctl); }
 }
#endif
 wfd = open(emmc_dev, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
 if (wfd >= 0) {
  unsigned char chunk[16384];
  /* Write payload (offset 2048..end) first with periodic fdatasync for real
   * physical eMMC progress, then commit the 2048 B ANDROID! header LAST so an
   * interrupted flash can never spoof an UP TO DATE header match. */
  uint32_t hdr_len = m.recovery_size > 2048U ? 2048U : m.recovery_size;
  uint32_t done = hdr_len;
  uint32_t next_sync = hdr_len + 262144U;
  write_ok = 1;
  while (done < m.recovery_size) {
   uint32_t rem = m.recovery_size - done;
   size_t want = rem > sizeof chunk ? sizeof chunk : rem;
   if (ota_pread_all(tfd, chunk, want, done) != 0) { write_ok = 0; break; }
   size_t pad = (want + 511U) & ~511U;
   if (pad > want) memset(chunk + want, 0, pad - want);
   if (done + pad > OTA_RECOVERY_MAX_BYTES) { write_ok = 0; break; }
   if (ota_pwrite_all(wfd, chunk, pad, rec_off + done) != 0) { write_ok = 0; break; }
   done += (uint32_t)want;
   if (done >= next_sync || done == m.recovery_size) {
#ifdef __linux__
    if (fdatasync(wfd) != 0) { write_ok = 0; break; }
#else
    if (fsync(wfd) != 0) { write_ok = 0; break; }
#endif
    char prog[128];
    snprintf(prog, sizeof prog, "OTA RECOVERY WRITING: %u/%u KiB (%.32s)...\n",
             (done - hdr_len) / 1024U, m.recovery_size / 1024U, m.build);
    ota_write_status_file(run_dir, prog);
    next_sync = done + 262144U;
   }
  }
  if (write_ok && hdr_len > 0) {
   if (ota_pread_all(tfd, chunk, hdr_len, 0) != 0 ||
       ota_pwrite_all(wfd, chunk, (hdr_len + 511U) & ~511U, rec_off) != 0)
    write_ok = 0;
  }
  if (write_ok && fsync(wfd) != 0) write_ok = 0;
  if (write_ok) {
   char prog[128];
   snprintf(prog, sizeof prog, "OTA RECOVERY WRITING: %u/%u KiB (%.32s)...\n",
            m.recovery_size / 1024U, m.recovery_size / 1024U, m.build);
   ota_write_status_file(run_dir, prog);
  }
#ifdef __linux__
  if (is_blk) {
   (void)ioctl(wfd, BLKFLSBUF, 0);
   int ro_one = 1;
   (void)ioctl(wfd, BLKROSET, &ro_one);
  }
#endif
  if (close(wfd) != 0) write_ok = 0;
 }
 /* ALWAYS re-lock kernel write gate immediately after write! */
 (void)ota_write_sysfs_token(unlock_path, "LOCK\n");
 close(tfd);
 (void)unlink(tmp);
 if (!write_ok) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: eMMC write/sync failed (gate re-locked)\n");
  return -1;
 }
 ota_write_status_file(run_dir, "OTA RECOVERY VERIFYING: reading back eMMC SHA-256...\n");
 int vfd = open(emmc_dev, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
 if (vfd < 0) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: readback open failed\n");
  return -1;
 }
 char rb_sha[65] = "";
 int rb_ok = (ota_hash_range_fd(vfd, rec_off, m.recovery_size, rb_sha, run_dir, m.build) == 0 &&
              strcmp(rb_sha, m.recovery_sha256) == 0);
 close(vfd);
 if (!rb_ok) {
  snprintf(status_out, status_cap, "OTA RECOVERY FAIL: readback SHA256 mismatch!\n");
  return -1;
 }
 snprintf(status_out, status_cap,
          "OTA RECOVERY OK: %.32s (%.16s) %u KiB readback SHA256 verified - zrestartuj do Recovery\n",
          m.build, m.runtime, m.recovery_size / 1024U);
 return 0;
}

static int ota_flash_recovery(const char *run_dir, const char *base_url,
                              int allow_local, const char *emmc_dev_override,
                              const char *layout_override, const char *unlock_override,
                              char *status_out, size_t status_cap) {
 struct ota_source src;
 memset(&src, 0, sizeof src);
 src.is_smb = 0;
 src.base_url = (base_url && *base_url) ? base_url : OTA_DEFAULT_BASE_URL;
 src.allow_local = allow_local;
 return ota_flash_recovery_with_source(run_dir, &src, emmc_dev_override,
                                       layout_override, unlock_override,
                                       status_out, status_cap);
}

#ifdef PD10_SMB_UPLOAD_H
static int ota_smb_flash_recovery(const char *run_dir, const char *bind_ip,
                                  const char *unc_raw, const char *user, const char *pass,
                                  const char *emmc_dev_override,
                                  const char *layout_override, const char *unlock_override,
                                  char *status_out, size_t status_cap) {
 struct ota_source src;
 memset(&src, 0, sizeof src);
 src.is_smb = 1;
 src.run_dir = run_dir;
 src.bind_ip = bind_ip;
 src.smb_unc = (unc_raw && *unc_raw) ? unc_raw : SMB_DEFAULT_OTA_SHARE;
 src.smb_user = user;
 src.smb_pass = pass;
 return ota_flash_recovery_with_source(run_dir, &src, emmc_dev_override,
                                       layout_override, unlock_override,
                                       status_out, status_cap);
}
#endif

static int ota_write_raw_part(int wfd, int src_fd, uint64_t part_off, uint32_t img_size,
                              uint32_t max_bytes, uint32_t hdr_len, const char *run_dir,
                              const char *build, const char *label) {
 unsigned char chunk[32768];
 uint32_t done = hdr_len;
 uint32_t next_sync = hdr_len + 524288U;
 while (done < img_size) {
  uint32_t rem = img_size - done;
  size_t want = rem > sizeof chunk ? sizeof chunk : rem;
  if (ota_pread_all(src_fd, chunk, want, done) != 0) return -1;
  size_t pad = (want + 511U) & ~511U;
  if (pad > want) memset(chunk + want, 0, pad - want);
  if (done + pad > max_bytes) return -1;
  if (ota_pwrite_all(wfd, chunk, pad, part_off + done) != 0) return -1;
  done += (uint32_t)want;
  if (done >= next_sync || done == img_size) {
#ifdef __linux__
   if (fdatasync(wfd) != 0) return -1;
#else
   if (fsync(wfd) != 0) return -1;
#endif
   char prog[160];
   snprintf(prog, sizeof prog, "OTA FULL %s: %u/%u KiB (%.32s)...\n",
            label, done / 1024U, img_size / 1024U, build);
   ota_write_status_file(run_dir, prog);
   next_sync = done + 524288U;
  }
 }
 if (hdr_len > 0) {
  if (ota_pread_all(src_fd, chunk, hdr_len, 0) != 0 ||
      ota_pwrite_all(wfd, chunk, (hdr_len + 511U) & ~511U, part_off) != 0)
   return -1;
 }
 return fsync(wfd) == 0 ? 0 : -1;
}

static int ota_download_verified_image(const struct ota_source *src, const char *name,
                                       const char *tmp_path, uint32_t expected_size,
                                       const char *expected_sha, uint32_t max_bytes,
                                       const char *run_dir, const char *label,
                                       int *fd_out, char *err_out, size_t err_cap) {
 (void)unlink(tmp_path);
 int fd = open(tmp_path, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
 if (fd < 0) { snprintf(err_out, err_cap, "tmp open failed"); return -1; }
 struct ota_sink sink;
 memset(&sink, 0, sizeof sink);
 sink.fd = fd;
 sink.max_bytes = max_bytes;
 sink.prog_run_dir = run_dir;
 sink.prog_label = label;
 sink.prog_total = expected_size;
 sink.prog_next = 262144U;
 err_out[0] = 0;
 int rc = ota_source_fetch(src, name, &sink, err_out, err_cap);
 char got_sha[65] = "";
 if (rc == 0) ota_sha256_final(&sink.sha, got_sha);
 if (rc != 0 || sink.written != expected_size || strcmp(got_sha, expected_sha) != 0) {
  close(fd);
  (void)unlink(tmp_path);
  if (rc == 0 && sink.written != expected_size) snprintf(err_out, err_cap, "size mismatch");
  else if (rc == 0) snprintf(err_out, err_cap, "SHA256 mismatch");
  return -1;
 }
 *fd_out = fd;
 return 0;
}

static int ota_flash_full_system_with_source(const char *run_dir,
                                             const struct ota_source *src,
                                             const char *emmc_dev_override,
                                             const char *layout_override,
                                             const char *unlock_override,
                                             char *status_out, size_t status_cap) {
 const char *layout_path = (layout_override && *layout_override)
  ? layout_override : "/sys/bus/platform/devices/c1220000.mmc/emmc_layout";
 const char *unlock_path = (unlock_override && *unlock_override)
  ? unlock_override : "/sys/bus/platform/devices/c1220000.mmc/ota_full_unlock";
 char emmc_dev[PATH_MAX];
 if (emmc_dev_override && *emmc_dev_override) {
  if (ota_copy_str(emmc_dev, sizeof emmc_dev, emmc_dev_override) != 0) {
   snprintf(status_out, status_cap, "OTA FULL FAIL: ścieżka eMMC za długa\n");
   return -1;
  }
 } else if (ota_find_emmc_block_dev(emmc_dev, sizeof emmc_dev) != 0) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: nie znaleziono urządzenia eMMC\n");
  return -1;
 }
 uint32_t mbr_lba = 0;
 if (ota_read_emmc_layout(layout_path, &mbr_lba) != 0) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: EXT_CSD emmc_layout niezweryfikowany\n");
  return -1;
 }
 char m_buf[OTA_MAX_MANIFEST + 1];
 struct ota_sink msink;
 memset(&msink, 0, sizeof msink);
 msink.fd = -1;
 msink.mem = m_buf;
 msink.mem_cap = sizeof m_buf;
 msink.max_bytes = OTA_MAX_MANIFEST;
 char err[64] = "";
 if (ota_source_fetch(src, OTA_MANIFEST_NAME, &msink, err, sizeof err) != 0) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: manifest (%s)\n", err);
  return -1;
 }
 m_buf[msink.written] = 0;
 struct ota_manifest m;
 if (ota_parse_manifest(m_buf, msink.written, &m) != 0 || !m.has_bootimg || !m.has_system) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: manifest nie zawiera boot.img + system.squashfs\n");
  return -1;
 }
 char ota_dir[PATH_MAX], boot_tmp[PATH_MAX], sys_tmp[PATH_MAX];
 if (ota_join2(ota_dir, sizeof ota_dir, run_dir, "ota") != 0 || ota_ensure_dir(ota_dir) != 0 ||
     ota_join2(boot_tmp, sizeof boot_tmp, ota_dir, ".boot.tmp") != 0 ||
     ota_join2(sys_tmp, sizeof sys_tmp, ota_dir, ".system.tmp") != 0) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: błąd ścieżki tmp\n");
  return -1;
 }
 ota_write_status_file(run_dir, "OTA FULL: pobieranie boot.img...\n");
 int bfd = -1, sfd = -1;
 if (ota_download_verified_image(src, "boot.img", boot_tmp, m.bootimg_size, m.bootimg_sha256,
                                 OTA_BOOTIMG_MAX_BYTES, run_dir, m.build, &bfd, err, sizeof err) != 0) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: boot.img (%s)\n", err);
  return -1;
 }
 ota_write_status_file(run_dir, "OTA FULL: pobieranie system.squashfs...\n");
 if (ota_download_verified_image(src, "system.squashfs", sys_tmp, m.system_size, m.system_sha256,
                                 OTA_SYSTEM_MAX_BYTES, run_dir, m.build, &sfd, err, sizeof err) != 0) {
  close(bfd); (void)unlink(boot_tmp);
  snprintf(status_out, status_cap, "OTA FULL FAIL: system.squashfs (%s)\n", err);
  return -1;
 }
 unsigned char bmag[8] = {0}, smag[4] = {0};
 if (ota_pread_all(bfd, bmag, 8, 0) != 0 || memcmp(bmag, "ANDROID!", 8) != 0 ||
     ota_pread_all(sfd, smag, 4, 0) != 0 || memcmp(smag, "hsqs", 4) != 0) {
  close(bfd); close(sfd);
  (void)unlink(boot_tmp); (void)unlink(sys_tmp);
  snprintf(status_out, status_cap, "OTA FULL FAIL: niepoprawny nagłówek ANDROID! lub SquashFS\n");
  return -1;
 }
 if (ota_write_sysfs_token(unlock_path, "UNLOCK-FULL-SYSTEM-OTA\n") != 0) {
  close(bfd); close(sfd);
  (void)unlink(boot_tmp); (void)unlink(sys_tmp);
  snprintf(status_out, status_cap, "OTA FULL FAIL: brak bramki ota_full_unlock (wgraj raz przez USB)\n");
  return -1;
 }
 uint64_t sys_off = ((uint64_t)mbr_lba + (uint64_t)OTA_SYSTEM_REL_SECTOR) * 512ULL;
 uint64_t boot_off = ((uint64_t)mbr_lba + (uint64_t)OTA_BOOTIMG_REL_SECTOR) * 512ULL;
 int write_ok = 0;
#ifdef __linux__
 int is_blk = 0;
 struct stat dst_st;
 if (lstat(emmc_dev, &dst_st) == 0 && S_ISBLK(dst_st.st_mode)) is_blk = 1;
 if (is_blk) {
  int ctl = open(emmc_dev, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (ctl >= 0) { int ro_zero = 0; (void)ioctl(ctl, BLKROSET, &ro_zero); close(ctl); }
 }
#endif
 int wfd = open(emmc_dev, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
 if (wfd >= 0) {
  write_ok = (ota_write_raw_part(wfd, sfd, sys_off, m.system_size, OTA_SYSTEM_MAX_BYTES,
                                 4096U, run_dir, m.build, "SYSTEM") == 0 &&
              ota_write_raw_part(wfd, bfd, boot_off, m.bootimg_size, OTA_BOOTIMG_MAX_BYTES,
                                 2048U, run_dir, m.build, "BOOTIMG") == 0);
#ifdef __linux__
  if (is_blk) {
   (void)ioctl(wfd, BLKFLSBUF, 0);
   int ro_one = 1;
   (void)ioctl(wfd, BLKROSET, &ro_one);
  }
#endif
  if (close(wfd) != 0) write_ok = 0;
 }
 (void)ota_write_sysfs_token(unlock_path, "LOCK\n");
 close(bfd); close(sfd);
 (void)unlink(boot_tmp); (void)unlink(sys_tmp);
 if (!write_ok) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: błąd zapisu eMMC (bramka zablokowana)\n");
  return -1;
 }
 ota_write_status_file(run_dir, "OTA FULL VERIFYING: readback SHA-256 SYSTEM + BOOTIMG...\n");
 int vfd = open(emmc_dev, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
 if (vfd < 0) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: błąd otwarcia do readbacku\n");
  return -1;
 }
 char rb_sys[65] = "", rb_boot[65] = "";
 int rb_ok = (ota_hash_range_fd(vfd, sys_off, m.system_size, rb_sys, run_dir, m.build) == 0 &&
              strcmp(rb_sys, m.system_sha256) == 0 &&
              ota_hash_range_fd(vfd, boot_off, m.bootimg_size, rb_boot, run_dir, m.build) == 0 &&
              strcmp(rb_boot, m.bootimg_sha256) == 0);
 close(vfd);
 if (!rb_ok) {
  snprintf(status_out, status_cap, "OTA FULL FAIL: niezgodność readback SHA-256!\n");
  return -1;
 }
 snprintf(status_out, status_cap,
          "OTA FULL OK: %.32s BOOTIMG(%u KiB)+SYSTEM(%u KiB) SHA-256 OK — zrestartuj tablet!\n",
          m.build, m.bootimg_size / 1024U, m.system_size / 1024U);
 return 0;
}

static int __attribute__((unused)) ota_flash_full_system(const char *run_dir, const char *base_url,
                                 int allow_local, const char *emmc_dev_override,
                                 const char *layout_override, const char *unlock_override,
                                 char *status_out, size_t status_cap) {
 struct ota_source src;
 memset(&src, 0, sizeof src);
 src.is_smb = 0;
 src.base_url = (base_url && *base_url) ? base_url : OTA_DEFAULT_BASE_URL;
 src.allow_local = allow_local;
 return ota_flash_full_system_with_source(run_dir, &src, emmc_dev_override,
                                          layout_override, unlock_override,
                                          status_out, status_cap);
}

#ifdef PD10_SMB_UPLOAD_H
static int __attribute__((unused)) ota_smb_flash_full_system(const char *run_dir, const char *bind_ip,
                                     const char *unc_raw, const char *user, const char *pass,
                                     const char *emmc_dev_override,
                                     const char *layout_override, const char *unlock_override,
                                     char *status_out, size_t status_cap) {
 struct ota_source src;
 memset(&src, 0, sizeof src);
 src.is_smb = 1;
 src.run_dir = run_dir;
 src.bind_ip = bind_ip;
 src.smb_unc = (unc_raw && *unc_raw) ? unc_raw : SMB_DEFAULT_OTA_SHARE;
 src.smb_user = user;
 src.smb_pass = pass;
 return ota_flash_full_system_with_source(run_dir, &src, emmc_dev_override,
                                          layout_override, unlock_override,
                                          status_out, status_cap);
}
#endif

#endif
