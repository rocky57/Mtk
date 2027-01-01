/* SPDX-License-Identifier: GPL-2.0-only */
/* Generic PD10 multimedia stream player (/bin/pd10-video).
 * One parent player for ALL apps (YouTube MP4/HLS, Home Assistant MJPEG/HLS/RTSP,
 * local files, future intercom/LAN streams):
 *  - Video decode: FFmpeg ARMv7 NEON (H.264 / MJPEG) -> hardware MT6575 MDP I420->RGB565
 *    via pd10-vcodec-engine.h (/dev/pd10-vcodec) -> shared mmap /run/pd10/media-frame.raw (PD56)
 *  - Audio decode: AAC / MP3 / PCM -> 48 kHz S16_LE stereo ALSA with shared /run/pd10/pcm.lock
 *    and immediate preemption by offline alarm (/run/pd10/alarm-pcm-priority).
 *  - Secrets: optional HTTP header (e.g. HA Bearer token) loaded from 0600 --auth-file,
 *    immediately unlinked and scrubbed from RAM (never in argv, ps, logs or state). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sound/asound.h>
#endif

#include "pd10-vcodec-engine.h"

#ifdef PD10_VIDEO_HAVE_FFMPEG
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libavutil/opt.h>
#include <libavutil/time.h>
#include <libswresample/swresample.h>
#endif

static volatile sig_atomic_t g_stop = 0;
static volatile sig_atomic_t g_pause_sig = 0;

static void on_term(int sig) { (void)sig; g_stop = 1; }
static void on_usr1(int sig) { (void)sig; g_pause_sig = 1; }

static void secure_zero(void *p, size_t n)
{
	volatile unsigned char *v = (volatile unsigned char *)p;
	while (n--) *v++ = 0U;
}

static __attribute__((unused)) uint64_t mono_ms(void)
{
	struct timespec ts;
	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0ULL;
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static __attribute__((unused)) void sleep_ms(unsigned ms)
{
	struct timespec ts;
	ts.tv_sec = ms / 1000U;
	ts.tv_nsec = (long)(ms % 1000U) * 1000000L;
	while (nanosleep(&ts, &ts) != 0 && errno == EINTR && !g_stop) {}
}

struct video_cfg {
	const char *owner;
	const char *kind;
	const char *url;
	const char *title;
	const char *user_agent;
	const char *audio_url;
	const char *auth_file;
	const char *frame_path;
	const char *state_path;
	const char *ctrl_path;
	const char *pcm_lock;
	const char *alarm_prio;
	int selftest;
};

static int read_auth_file_once(const char *path, char *out, size_t cap)
{
	if (!path || !path[0] || !out || cap < 16U) return 0;
	out[0] = 0;
#ifdef O_CLOEXEC
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
#else
	int fd = open(path, O_RDONLY | O_NOFOLLOW);
#endif
	if (fd < 0) return -errno;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
	    st.st_size >= (off_t)cap || (st.st_mode & 077) != 0) {
		close(fd);
		unlink(path);
		return -EPERM;
	}
	ssize_t n = read(fd, out, cap - 1U);
	close(fd);
	unlink(path);
	if (n <= 0) {
		out[0] = 0;
		return -EIO;
	}
	out[n] = 0;
	while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = 0;
	return 1;
}

static void sanitize_line(char *dst, size_t cap, const char *src)
{
	size_t o = 0;
	if (!dst || !cap) return;
	if (!src) { dst[0] = 0; return; }
	for (; *src && o + 1U < cap; src++) {
		unsigned char c = (unsigned char)*src;
		dst[o++] = (c < 0x20U || c == '\n' || c == '\r') ? ' ' : (char)c;
	}
	dst[o] = 0;
}

static void write_state(const struct video_cfg *cfg, const char *state,
			const char *backend, const char *codec,
			uint32_t w, uint32_t h, unsigned fps,
			int pos_s, int dur_s, const char *msg)
{
	if (!cfg || !cfg->state_path || !cfg->state_path[0]) return;
	char tmp[PATH_MAX];
	if (snprintf(tmp, sizeof(tmp), "%s.tmp.%ld", cfg->state_path, (long)getpid()) >= (int)sizeof(tmp))
		return;
	char stitle[160], smsg[192];
	sanitize_line(stitle, sizeof(stitle), cfg->title ? cfg->title : "");
	sanitize_line(smsg, sizeof(smsg), msg ? msg : "");
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
	if (fd < 0) return;
	FILE *f = fdopen(fd, "wb");
	if (!f) { close(fd); unlink(tmp); return; }
	fprintf(f,
		"STATE=%s\nOWNER=%s\nKIND=%s\nTITLE=%s\nBACKEND=%s\nCODEC=%s\n"
		"W=%u\nH=%u\nFPS=%u\nPOS_S=%d\nDUR_S=%d\nMSG=%s\n",
		state ? state : "IDLE",
		cfg->owner ? cfg->owner : "media",
		cfg->kind ? cfg->kind : "video",
		stitle,
		backend ? backend : "CPU",
		codec ? codec : "none",
		(unsigned)w, (unsigned)h, fps,
		pos_s < 0 ? 0 : pos_s,
		dur_s < 0 ? 0 : dur_s,
		smsg);
	if (fclose(f) == 0) {
		if (rename(tmp, cfg->state_path) != 0) unlink(tmp);
	} else {
		unlink(tmp);
	}
}

enum ctrl_action {
	CTRL_NONE = 0,
	CTRL_STOP,
	CTRL_PAUSE,
	CTRL_RESUME,
	CTRL_SEEK_REL,
	CTRL_SEEK_ABS
};

static enum ctrl_action poll_ctrl(const char *ctrl_path, int *arg_out)
{
	if (arg_out) *arg_out = 0;
	if (!ctrl_path || !ctrl_path[0]) return CTRL_NONE;
	int fd = open(ctrl_path, O_RDONLY | O_NOFOLLOW);
	if (fd < 0) return CTRL_NONE;
	char buf[128];
	ssize_t n = read(fd, buf, sizeof(buf) - 1U);
	close(fd);
	unlink(ctrl_path);
	if (n <= 0) return CTRL_NONE;
	buf[n] = 0;
	while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' '))
		buf[--n] = 0;
	if (!strcmp(buf, "stop")) return CTRL_STOP;
	if (!strcmp(buf, "pause")) return CTRL_PAUSE;
	if (!strcmp(buf, "resume")) return CTRL_RESUME;
	if (!strncmp(buf, "seek_abs ", 9)) {
		if (arg_out) *arg_out = atoi(buf + 9);
		return CTRL_SEEK_ABS;
	}
	if (!strncmp(buf, "seek ", 5)) {
		if (arg_out) *arg_out = atoi(buf + 5);
		return CTRL_SEEK_REL;
	}
	return CTRL_NONE;
}

static __attribute__((unused)) int alarm_preempts(const struct video_cfg *cfg)
{
	return (cfg && cfg->alarm_prio && cfg->alarm_prio[0] &&
		access(cfg->alarm_prio, F_OK) == 0);
}

#if defined(__linux__) && defined(PD10_VIDEO_HAVE_FFMPEG)
struct pd10_alsa_out {
	int lock_fd;
	int pcm_fd;
	unsigned rate;
};

static void alsa_close(struct pd10_alsa_out *a)
{
	if (!a) return;
	if (a->pcm_fd >= 0) {
		(void)ioctl(a->pcm_fd, SNDRV_PCM_IOCTL_DROP);
		close(a->pcm_fd);
		a->pcm_fd = -1;
	}
	if (a->lock_fd >= 0) {
		close(a->lock_fd);
		a->lock_fd = -1;
	}
}

static void alsa_exact(struct snd_pcm_hw_params *p, unsigned n, unsigned v)
{
	struct snd_interval *i = &p->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
	i->min = i->max = v;
	i->integer = 1;
}

static void alsa_mask(struct snd_pcm_hw_params *p, unsigned n, unsigned v)
{
	struct snd_mask *m = &p->masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK];
	memset(m, 0, sizeof(*m));
	m->bits[v / 32U] = 1U << (v % 32U);
}

static int alsa_open(struct pd10_alsa_out *a, const struct video_cfg *cfg, unsigned rate)
{
	memset(a, 0, sizeof(*a));
	a->lock_fd = -1;
	a->pcm_fd = -1;
	a->rate = rate ? rate : 48000U;
	if (alarm_preempts(cfg)) return -EBUSY;
	int lfd = open(cfg->pcm_lock, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (lfd < 0) return -errno;
	struct stat st;
	if (fstat(lfd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
	    (st.st_mode & 077) != 0 || flock(lfd, LOCK_EX | LOCK_NB) != 0) {
		close(lfd);
		return -EBUSY;
	}
	if (alarm_preempts(cfg)) { close(lfd); return -EBUSY; }
	int pfd = open("/dev/snd/pcmC0D0p", O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	if (pfd < 0) {
		int err = -errno;
		close(lfd);
		return err;
	}
	struct snd_pcm_hw_params hp;
	memset(&hp, 0, sizeof(hp));
	for (size_t i = 0; i < sizeof(hp.masks) / sizeof(hp.masks[0]); i++)
		memset(&hp.masks[i], 255, sizeof(hp.masks[i]));
	for (size_t i = 0; i < sizeof(hp.intervals) / sizeof(hp.intervals[0]); i++)
		hp.intervals[i].max = UINT_MAX;
	alsa_mask(&hp, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
	alsa_mask(&hp, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
	alsa_mask(&hp, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
	alsa_exact(&hp, SNDRV_PCM_HW_PARAM_CHANNELS, 2U);
	alsa_exact(&hp, SNDRV_PCM_HW_PARAM_RATE, a->rate);
	alsa_exact(&hp, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, 512U);
	alsa_exact(&hp, SNDRV_PCM_HW_PARAM_BUFFER_SIZE, 2048U);
	hp.rmask = UINT_MAX;
	if (ioctl(pfd, SNDRV_PCM_IOCTL_HW_PARAMS, &hp) < 0) goto fail;
	struct snd_pcm_sw_params sp;
	memset(&sp, 0, sizeof(sp));
	sp.period_step = 1;
	sp.avail_min = 512;
	sp.start_threshold = 512;
	sp.stop_threshold = 2048;
	sp.boundary = 2048;
	while (sp.boundary <= ((snd_pcm_uframes_t)LONG_MAX - 2048U) / 2U) sp.boundary *= 2U;
	if (ioctl(pfd, SNDRV_PCM_IOCTL_SW_PARAMS, &sp) < 0) goto fail;
	if (ioctl(pfd, SNDRV_PCM_IOCTL_PREPARE) < 0) goto fail;
	a->lock_fd = lfd;
	a->pcm_fd = pfd;
	return 0;
fail:
	{
		int err = -errno;
		close(pfd);
		close(lfd);
		return err;
	}
}

static unsigned read_live_local_volume(unsigned fallback)
{
	int fd = open("/run/pd10/local-volume.txt", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0) return fallback;
	struct stat st;
	char b[16];
	ssize_t n = -1;
	if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size < (off_t)sizeof(b))
		n = read(fd, b, sizeof(b) - 1);
	close(fd);
	if (n <= 0) return fallback;
	b[n] = 0;
	char *end = NULL;
	errno = 0;
	long v = strtol(b, &end, 10);
	if (errno || end == b || v < 0 || v > 100) return fallback;
	while (*end == '\r' || *end == '\n' || *end == ' ') end++;
	return *end == 0 ? (unsigned)v : fallback;
}

static int alsa_write_frames(struct pd10_alsa_out *a, const struct video_cfg *cfg,
			     int16_t *pcm, size_t frames)
{
	static unsigned vol_ticks;
	static unsigned cur_vol = 60;
	if (!a || a->pcm_fd < 0 || !pcm || !frames) return 0;
	if ((vol_ticks++ & 7U) == 0) cur_vol = read_live_local_volume(cur_vol);
	for (size_t i = 0; i < frames; i++) {
		int32_t mono = ((int32_t)pcm[2 * i] + (int32_t)pcm[2 * i + 1]) / 2;
		if (cur_vol == 0) mono = 0;
		else if (cur_vol < 100) mono = mono * (int32_t)cur_vol / 100;
		pcm[2 * i] = pcm[2 * i + 1] = (int16_t)mono;
	}
	const uint8_t *p = (const uint8_t *)pcm;
	unsigned retries = 0;
	while (frames > 0 && !g_stop) {
		if (alarm_preempts(cfg)) { g_stop = 1; return -EINTR; }
		struct snd_xferi x;
		memset(&x, 0, sizeof(x));
		x.buf = (void *)p;
		x.frames = frames;
		int rc = ioctl(a->pcm_fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x);
		int err = rc < 0 ? errno : (x.result < 0 ? (int)-x.result : 0);
		if (err) {
			if (err == EINTR) continue;
			if (err == EPIPE && retries++ < 3U) {
				if (ioctl(a->pcm_fd, SNDRV_PCM_IOCTL_PREPARE) == 0) continue;
			}
			return -err;
		}
		if (x.result <= 0) return -EIO;
		size_t done = (size_t)x.result;
		if (done > frames) done = frames;
		p += done * 4U;
		frames -= done;
		retries = 0;
	}
	return 0;
}
#endif

#ifdef PD10_VIDEO_HAVE_FFMPEG
static int ffmpeg_interrupt_cb(void *opaque)
{
	const struct video_cfg *cfg = (const struct video_cfg *)opaque;
	if (g_stop || alarm_preempts(cfg)) return 1;
	return 0;
}

static int publish_avframe(struct pd10_media_frame_writer *fw,
			   struct pd10_vcodec_engine *eng,
			   const AVFrame *f, uint32_t extra_flags)
{
	if (!f || f->width < 16 || f->height < 16) return -EINVAL;
	if (f->format == AV_PIX_FMT_YUV420P || f->format == AV_PIX_FMT_YUVJ420P) {
		uint32_t sw = (uint32_t)f->width & ~15U;
		uint32_t sh = (uint32_t)f->height & ~1U;
		if ((uint32_t)f->linesize[0] == sw && (uint32_t)f->linesize[1] == sw / 2U &&
		    (uint32_t)f->linesize[2] == sw / 2U) {
			return pd10_media_frame_publish_i420(
				fw, eng, f->data[0], f->data[1], f->data[2],
				sw, sw / 2U, sw / 2U, sw, sh, extra_flags);
		}
		uint32_t cw = sw / 2U, ch = sh / 2U;
		uint8_t *yb = malloc((size_t)sw * sh + (size_t)cw * ch * 2U);
		if (!yb) return -ENOMEM;
		uint8_t *ub = yb + (size_t)sw * sh;
		uint8_t *vb = ub + (size_t)cw * ch;
		for (uint32_t r = 0; r < sh; r++)
			memcpy(yb + (size_t)r * sw, f->data[0] + (size_t)r * (size_t)f->linesize[0], sw);
		for (uint32_t r = 0; r < ch; r++) {
			memcpy(ub + (size_t)r * cw, f->data[1] + (size_t)r * (size_t)f->linesize[1], cw);
			memcpy(vb + (size_t)r * cw, f->data[2] + (size_t)r * (size_t)f->linesize[2], cw);
		}
		int rc = pd10_media_frame_publish_i420(
			fw, eng, yb, ub, vb, sw, cw, cw, sw, sh, extra_flags);
		free(yb);
		return rc;
	}
	/* Convert 4:2:2 (e.g. MJPEG YUVJ422P) chroma vertically to I420 for hardware MDP. */
	if (f->format == AV_PIX_FMT_YUV422P || f->format == AV_PIX_FMT_YUVJ422P) {
		uint32_t sw = (uint32_t)f->width & ~1U;
		uint32_t sh = (uint32_t)f->height & ~1U;
		uint32_t cw = sw / 2U, ch = sh / 2U;
		uint8_t *u420 = malloc((size_t)cw * ch);
		uint8_t *v420 = malloc((size_t)cw * ch);
		if (!u420 || !v420) { free(u420); free(v420); return -ENOMEM; }
		for (uint32_t r = 0; r < ch; r++) {
			memcpy(u420 + (size_t)r * cw, f->data[1] + (size_t)(r * 2U) * (size_t)f->linesize[1], cw);
			memcpy(v420 + (size_t)r * cw, f->data[2] + (size_t)(r * 2U) * (size_t)f->linesize[2], cw);
		}
		int rc = pd10_media_frame_publish_i420(
			fw, eng, f->data[0], u420, v420,
			(uint32_t)f->linesize[0], cw, cw, sw, sh, extra_flags);
		free(u420);
		free(v420);
		return rc;
	}
	return -ENOTSUP;
}

#define GV_CHUNK_BYTES (1024 * 1024)

struct gv_chunk_ctx {
	const char *url;
	const char *ua;
	const struct video_cfg *cfg;
	AVIOContext *inner;
	int64_t pos;
	int64_t chunk_end;
	int64_t total_len;
};

static int gv_is_https(const char *url)
{
	if (!url || strncmp(url, "https://", 8)) return 0;
	const char *host = url + 8;
	size_t n = strcspn(host, "/?#");
	const char suffix[] = ".googlevideo.com";
	return (n == sizeof("googlevideo.com") - 1 && !memcmp(host, "googlevideo.com", n)) ||
		(n > sizeof(suffix) - 1 &&
		 !memcmp(host + n - (sizeof(suffix) - 1), suffix, sizeof(suffix) - 1));
}

static int64_t gv_parse_clen(const char *url)
{
	const char *p = strstr(url, "clen=");
	if (!p) return -1;
	if (p > url && p[-1] != '?' && p[-1] != '&') return -1;
	char *endp = NULL;
	long long v = strtoll(p + 5, &endp, 10);
	return (endp && endp > p + 5 && v > 0) ? (int64_t)v : -1;
}

static int gv_open_chunk(struct gv_chunk_ctx *g, int64_t start)
{
	avio_closep(&g->inner);
	if (g->total_len > 0 && start >= g->total_len) return AVERROR_EOF;
	int64_t end = start + GV_CHUNK_BYTES - 1;
	if (g->total_len > 0 && end >= g->total_len) end = g->total_len - 1;
	char chunk_url[3072];
	int n = snprintf(chunk_url, sizeof(chunk_url), "%s%srange=%lld-%lld",
			 g->url, strchr(g->url, '?') ? "&" : "?",
			 (long long)start, (long long)end);
	if (n < 0 || (size_t)n >= sizeof(chunk_url)) return AVERROR(EINVAL);
	AVDictionary *copts = NULL;
	av_dict_set(&copts, "rw_timeout", "12000000", 0);
	av_dict_set(&copts, "seekable", "0", 0);
	const char *ua = g->ua;
	if (!g->cfg->user_agent && strstr(g->url, "c=IOS"))
		ua = "com.google.ios.youtube/20.10.4 (iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)";
	else if (!g->cfg->user_agent && strstr(g->url, "c=ANDROID_VR"))
		ua = "com.google.android.apps.youtube.vr.oculus/1.61.48 (Linux; U; Android 12L) gzip";
	else if (!g->cfg->user_agent && strstr(g->url, "c=ANDROID"))
		ua = "com.google.android.youtube/20.10.38 (Linux; U; Android 14) gzip";
	av_dict_set(&copts, "user_agent", ua, 0);
	av_dict_set(&copts, "tls_verify", "1", 0);
	if (access("/etc/ssl/certs/ca-certificates.crt", R_OK) == 0)
		av_dict_set(&copts, "ca_file", "/etc/ssl/certs/ca-certificates.crt", 0);
	AVIOInterruptCB cb = { ffmpeg_interrupt_cb, (void *)g->cfg };
	int rc = avio_open2(&g->inner, chunk_url, AVIO_FLAG_READ, &cb, &copts);
	av_dict_free(&copts);
	if (rc == 0) {
		g->pos = start;
		g->chunk_end = end + 1;
	}
	return rc;
}

static int gv_read_packet(void *opaque, uint8_t *buf, int buf_size)
{
	struct gv_chunk_ctx *g = (struct gv_chunk_ctx *)opaque;
	for (int attempt = 0; attempt < 2; attempt++) {
		if (!g->inner || g->pos >= g->chunk_end) {
			int rc = gv_open_chunk(g, g->pos);
			if (rc < 0) return rc;
		}
		int64_t left = g->chunk_end - g->pos;
		int take = left < buf_size ? (int)left : buf_size;
		int r = avio_read(g->inner, buf, take);
		if (r > 0) {
			g->pos += r;
			return r;
		}
		if (r == AVERROR_EOF) {
			avio_closep(&g->inner);
			if (g->total_len > 0 && g->pos >= g->total_len) return AVERROR_EOF;
			continue;
		}
		return r;
	}
	return AVERROR_EOF;
}

static int64_t gv_seek(void *opaque, int64_t offset, int whence)
{
	struct gv_chunk_ctx *g = (struct gv_chunk_ctx *)opaque;
	if (whence == AVSEEK_SIZE) return g->total_len;
	int64_t npos = -1;
	if (whence == SEEK_SET) npos = offset;
	else if (whence == SEEK_CUR) npos = g->pos + offset;
	else if (whence == SEEK_END && g->total_len >= 0) npos = g->total_len + offset;
	if (npos < 0 || (g->total_len > 0 && npos > g->total_len)) return AVERROR(EINVAL);
	if (npos == g->pos) return npos;
	avio_closep(&g->inner);
	g->pos = npos;
	g->chunk_end = npos;
	return npos;
}

static int run_ffmpeg_player(const struct video_cfg *cfg, const char *auth_hdr)
{
	struct pd10_vcodec_engine eng;
	struct pd10_media_frame_writer fw;
	AVFormatContext *fmt = NULL, *afmt = NULL;
	AVIOContext *gv_avio = NULL, *agv_avio = NULL;
	struct gv_chunk_ctx gv, agv;
	memset(&gv, 0, sizeof(gv));
	memset(&agv, 0, sizeof(agv));
	gv.total_len = -1;
	agv.total_len = -1;
	int sep_aidx = -1;
	AVCodecContext *vctx = NULL, *actx = NULL;
	SwrContext *swr = NULL;
	AVPacket *pkt = NULL;
	AVFrame *vfrm = NULL, *afrm = NULL;
	int vidx = -1, aidx = -1, rc = 1;
	int is_live = (cfg->kind && !strcmp(cfg->kind, "mjpeg"));
	const char *backend = "CPU";
	const char *codec_name = "unknown";
#ifdef __linux__
	struct pd10_alsa_out alsa;
	alsa.lock_fd = -1;
	alsa.pcm_fd = -1;
	alsa.rate = 48000U;
#endif

	pd10_vcodec_engine_init(&eng);
	backend = eng.hw_mdp ? "MDP_HW" : "CPU";
	if (pd10_media_frame_writer_open(&fw, cfg->frame_path) != 0) {
		write_state(cfg, "ERROR", backend, codec_name, 0, 0, 0, 0, 0, "Błąd otwarcia bufora klatek");
		pd10_vcodec_engine_close(&eng);
		return 2;
	}
	write_state(cfg, "BUFFERING", backend, codec_name, 0, 0, 0, 0, 0, "Łączenie ze strumieniem...");

	fmt = avformat_alloc_context();
	if (!fmt) goto fail;
	fmt->interrupt_callback.callback = ffmpeg_interrupt_cb;
	fmt->interrupt_callback.opaque = (void *)cfg;

	/* FFmpeg logs may contain signed stream URLs, which must stay out of SMB. */
	int youtube = cfg->owner && !strcmp(cfg->owner, "yt");
	av_log_set_level(youtube ? AV_LOG_QUIET : AV_LOG_WARNING);
	AVDictionary *opts = NULL;
	av_dict_set(&opts, "rw_timeout", "12000000", 0);
	av_dict_set(&opts, "reconnect", "1", 0);
	av_dict_set(&opts, "reconnect_streamed", "1", 0);
	av_dict_set(&opts, "reconnect_delay_max", "2", 0);
	const char *ua = (cfg->user_agent && cfg->user_agent[0]) ? cfg->user_agent :
		(cfg->owner && !strcmp(cfg->owner, "yt"))
		? "com.google.ios.youtube/20.10.4 (iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)"
		: "PD10-Media/1.0";
	av_dict_set(&opts, "user_agent", ua, 0);
	if (youtube) av_dict_set(&opts, "tls_verify", "1", 0);
	if (access("/etc/ssl/certs/ca-certificates.crt", R_OK) == 0)
		av_dict_set(&opts, "ca_file", "/etc/ssl/certs/ca-certificates.crt", 0);
	if (auth_hdr && auth_hdr[0]) {
		char hdr_buf[512];
		snprintf(hdr_buf, sizeof(hdr_buf), "%s\r\n", auth_hdr);
		av_dict_set(&opts, "headers", hdr_buf, 0);
		secure_zero(hdr_buf, sizeof(hdr_buf));
	}

	int use_gv_chunk = (gv_is_https(cfg->url) &&
			    !strstr(cfg->url, ".m3u8") && !strstr(cfg->url, "hls_playlist"));
	fprintf(stderr, "[pd10-video] start owner=%s kind=%s backend=%s chunked=%d\n",
		cfg->owner ? cfg->owner : "media", cfg->kind ? cfg->kind : "video", backend, use_gv_chunk);
	int open_rc;
	if (use_gv_chunk) {
		unsigned char *io_buf = av_malloc(32768);
		if (!io_buf) { av_dict_free(&opts); goto fail; }
		gv.url = cfg->url;
		gv.ua = ua;
		gv.cfg = cfg;
		gv.total_len = gv_parse_clen(cfg->url);
		gv_avio = avio_alloc_context(io_buf, 32768, 0, &gv, gv_read_packet, NULL, gv_seek);
		if (!gv_avio) { av_free(io_buf); av_dict_free(&opts); goto fail; }
		fmt->pb = gv_avio;
		fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
		av_dict_free(&opts);
		open_rc = avformat_open_input(&fmt, "", NULL, NULL);
	} else {
		open_rc = avformat_open_input(&fmt, cfg->url, NULL, &opts);
		av_dict_free(&opts);
	}
	if (open_rc < 0) {
		char errbuf[96], msg[160];
		av_strerror(open_rc, errbuf, sizeof(errbuf));
		fprintf(stderr, "[pd10-video] open_input rc=%d (%s)\n", open_rc, errbuf);
		snprintf(msg, sizeof(msg), "Nie można otworzyć strumienia: %.80s", errbuf);
		write_state(cfg, "ERROR", backend, codec_name, 0, 0, 0, 0, 0, msg);
		goto fail;
	}
	fmt->max_analyze_duration = is_live ? 1500000 : 3000000;
	fmt->probesize = is_live ? 262144 : 1048576;
	int info_rc = avformat_find_stream_info(fmt, NULL);
	if (info_rc < 0) {
		char errbuf[96];
		av_strerror(info_rc, errbuf, sizeof(errbuf));
		fprintf(stderr, "[pd10-video] find_stream_info rc=%d (%s)\n", info_rc, errbuf);
		write_state(cfg, "ERROR", backend, codec_name, 0, 0, 0, 0, 0, "Brak rozpoznanych ścieżek w strumieniu");
		goto fail;
	}
	for (unsigned i = 0; i < fmt->nb_streams; i++) {
		enum AVMediaType t = fmt->streams[i]->codecpar->codec_type;
		if (t == AVMEDIA_TYPE_VIDEO && vidx < 0) vidx = (int)i;
		else if (t == AVMEDIA_TYPE_AUDIO && aidx < 0 && !is_live) aidx = (int)i;
	}
	if (vidx < 0) {
		write_state(cfg, "ERROR", backend, codec_name, 0, 0, 0, 0, 0, "Strumień nie zawiera ścieżki wideo");
		goto fail;
	}

	const AVCodec *vc = avcodec_find_decoder(fmt->streams[vidx]->codecpar->codec_id);
	if (!vc) {
		write_state(cfg, "ERROR", backend, codec_name, 0, 0, 0, 0, 0, "Nieobsługiwany kodek wideo");
		goto fail;
	}
	codec_name = vc->name ? vc->name : "video";
	vctx = avcodec_alloc_context3(vc);
	if (!vctx || avcodec_parameters_to_context(vctx, fmt->streams[vidx]->codecpar) < 0) goto fail;
	vctx->thread_count = 1;
	vctx->flags2 |= AV_CODEC_FLAG2_FAST;
	if (avcodec_open2(vctx, vc, NULL) < 0) {
		write_state(cfg, "ERROR", backend, codec_name, 0, 0, 0, 0, 0, "Błąd inicjalizacji dekodera wideo");
		goto fail;
	}

	const char *sep_aurl = youtube && aidx < 0 && !is_live ? cfg->audio_url : NULL;
	if (sep_aurl && *sep_aurl) {
		afmt = avformat_alloc_context();
		if (afmt) {
			afmt->interrupt_callback.callback = ffmpeg_interrupt_cb;
			afmt->interrupt_callback.opaque = (void *)cfg;
			int aopen = -1;
			if (gv_is_https(sep_aurl)) {
				unsigned char *abuf = av_malloc(32768);
				if (abuf) {
					agv.url = sep_aurl;
					agv.ua = ua;
					agv.cfg = cfg;
					agv.total_len = gv_parse_clen(sep_aurl);
					agv_avio = avio_alloc_context(abuf, 32768, 0, &agv, gv_read_packet, NULL, gv_seek);
					if (agv_avio) {
						afmt->pb = agv_avio;
						afmt->flags |= AVFMT_FLAG_CUSTOM_IO;
						aopen = avformat_open_input(&afmt, "", NULL, NULL);
					} else {
						av_free(abuf);
					}
				}
			} else {
				AVDictionary *aopts = NULL;
				av_dict_set(&aopts, "rw_timeout", "12000000", 0);
				av_dict_set(&aopts, "user_agent", ua, 0);
				av_dict_set(&aopts, "tls_verify", "1", 0);
				if (access("/etc/ssl/certs/ca-certificates.crt", R_OK) == 0)
					av_dict_set(&aopts, "ca_file", "/etc/ssl/certs/ca-certificates.crt", 0);
				aopen = avformat_open_input(&afmt, sep_aurl, NULL, &aopts);
				av_dict_free(&aopts);
			}
			if (aopen == 0 && avformat_find_stream_info(afmt, NULL) >= 0) {
				for (unsigned i = 0; i < afmt->nb_streams; i++) {
					if (afmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
						sep_aidx = (int)i;
						break;
					}
				}
			}
			if (sep_aidx < 0) {
				avformat_close_input(&afmt);
				if (agv_avio) { av_freep(&agv_avio->buffer); avio_context_free(&agv_avio); }
				avio_closep(&agv.inner);
			}
		}
	}

	AVFormatContext *au_fmt = (sep_aidx >= 0) ? afmt : fmt;
	int au_idx = (sep_aidx >= 0) ? sep_aidx : aidx;
	if (au_idx >= 0) {
		const AVCodec *ac = avcodec_find_decoder(au_fmt->streams[au_idx]->codecpar->codec_id);
		if (ac) {
			actx = avcodec_alloc_context3(ac);
			if (actx && avcodec_parameters_to_context(actx, au_fmt->streams[au_idx]->codecpar) >= 0 &&
			    avcodec_open2(actx, ac, NULL) >= 0) {
#ifdef __linux__
				if (alsa_open(&alsa, cfg, 48000U) == 0) {
					AVChannelLayout out_ch = AV_CHANNEL_LAYOUT_STEREO;
					AVChannelLayout in_ch = actx->ch_layout;
					if (in_ch.nb_channels <= 0)
						av_channel_layout_default(&in_ch, 2);
					if (swr_alloc_set_opts2(&swr, &out_ch, AV_SAMPLE_FMT_S16, 48000,
								&in_ch, actx->sample_fmt, actx->sample_rate,
								0, NULL) != 0 || swr_init(swr) < 0) {
						swr_free(&swr);
						alsa_close(&alsa);
					}
				}
#endif
			} else {
				avcodec_free_context(&actx);
			}
		}
	}

	pkt = av_packet_alloc();
	vfrm = av_frame_alloc();
	afrm = av_frame_alloc();
	if (!pkt || !vfrm || !afrm) goto fail;

	int dur_s = (fmt->duration > 0 && fmt->duration != AV_NOPTS_VALUE) ?
		    (int)(fmt->duration / AV_TIME_BASE) : 0;
	int paused = 0, pos_s = 0;
	uint64_t t_start_ms = mono_ms();
	uint64_t fps_win_ms = t_start_ms;
	uint64_t state_next_ms = t_start_ms;
	unsigned fps_cnt = 0, cur_fps = 0;
	double base_pts = -1.0;
	uint64_t base_wall_ms = t_start_ms;
	uint32_t last_w = (uint32_t)vctx->width, last_h = (uint32_t)vctx->height;
	uint32_t extra_flags = is_live ? PD10_MEDIA_FRAME_FLAG_LIVE : 0U;

	int first_frame = 0, stopped_by_control = 0;
	write_state(cfg, "BUFFERING", backend, codec_name, last_w, last_h, 0, 0, dur_s,
		    "Oczekiwanie na pierwszą klatkę");

	while (!g_stop && !alarm_preempts(cfg)) {
		if (g_pause_sig) { g_pause_sig = 0; paused = !paused; }
		int carg = 0;
		enum ctrl_action act = poll_ctrl(cfg->ctrl_path, &carg);
		if (act == CTRL_STOP) { stopped_by_control = 1; break; }
		if (act == CTRL_PAUSE) {
			paused = 1;
			write_state(cfg, "PAUSED", backend, codec_name, last_w, last_h, 0, pos_s, dur_s, "Wstrzymano");
		} else if (act == CTRL_RESUME) {
			paused = 0;
			base_pts = -1.0;
			write_state(cfg, first_frame ? "PLAYING" : "BUFFERING", backend, codec_name,
				    last_w, last_h, cur_fps, pos_s, dur_s,
				    first_frame ? "Odtwarzanie" : "Oczekiwanie na pierwszą klatkę");
		} else if ((act == CTRL_SEEK_REL || act == CTRL_SEEK_ABS) && !is_live && dur_s > 0) {
			int target = (act == CTRL_SEEK_ABS) ? carg : (pos_s + carg);
			if (target < 0) target = 0;
			if (target > dur_s) target = dur_s;
			int64_t ts = (int64_t)target * AV_TIME_BASE;
			if (av_seek_frame(fmt, -1, ts, AVSEEK_FLAG_BACKWARD) >= 0) {
				if (afmt && sep_aidx >= 0)
					(void)av_seek_frame(afmt, -1, ts, AVSEEK_FLAG_BACKWARD);
				avcodec_flush_buffers(vctx);
				if (actx) avcodec_flush_buffers(actx);
				pos_s = target;
				base_pts = -1.0;
			}
		}
		if (paused) {
			sleep_ms(40U);
			continue;
		}
		int r = av_read_frame(fmt, pkt);
		if (r < 0) {
			if (r == AVERROR_EOF || g_stop || alarm_preempts(cfg)) break;
			if (r == AVERROR(EAGAIN)) { sleep_ms(10U); continue; }
			char err[96], msg[160];
			av_strerror(r, err, sizeof(err));
			snprintf(msg, sizeof(msg), "Przerwano odczyt strumienia: %.80s", err);
			write_state(cfg, "ERROR", backend, codec_name, last_w, last_h, 0, pos_s, dur_s, msg);
			goto fail;
		}
		if (pkt->stream_index == vidx) {
			if (avcodec_send_packet(vctx, pkt) == 0) {
				while (avcodec_receive_frame(vctx, vfrm) == 0 && !g_stop) {
					double pts = 0.0;
					if (vfrm->best_effort_timestamp != AV_NOPTS_VALUE)
						pts = (double)vfrm->best_effort_timestamp *
						      av_q2d(fmt->streams[vidx]->time_base);
					uint64_t now_ms = mono_ms();
					if (!is_live && pts >= 0.0) {
						if (base_pts < 0.0) {
							base_pts = pts;
							base_wall_ms = now_ms;
						} else {
							int64_t target_ms = (int64_t)base_wall_ms +
									    (int64_t)((pts - base_pts) * 1000.0);
							int64_t diff = target_ms - (int64_t)now_ms;
							if (diff > 5 && diff < 2000) sleep_ms((unsigned)diff);
							else if (diff < -180) continue; /* drop late frame */
						}
						pos_s = (int)pts;
					}
					int used = publish_avframe(&fw, &eng, vfrm, extra_flags);
					if (used >= 0) {
						backend = used ? "MDP_HW" : "CPU";
						last_w = (uint32_t)vfrm->width;
						last_h = (uint32_t)vfrm->height;
						fps_cnt++;
						if (!first_frame) state_next_ms = 0;
						first_frame = 1;
					}
					now_ms = mono_ms();
					if (now_ms >= fps_win_ms + 1000ULL) {
						cur_fps = fps_cnt;
						fps_cnt = 0;
						fps_win_ms = now_ms;
					}
					if (first_frame && now_ms >= state_next_ms) {
						state_next_ms = now_ms + 1000ULL;
						write_state(cfg, "PLAYING", backend, codec_name,
							    last_w, last_h, cur_fps, pos_s, dur_s,
							    is_live ? "Podgląd na żywo" : "Odtwarzanie");
					}
				}
			}
		} else if (sep_aidx < 0 && pkt->stream_index == aidx && actx && swr) {
			if (avcodec_send_packet(actx, pkt) == 0) {
				while (avcodec_receive_frame(actx, afrm) == 0 && !g_stop) {
#ifdef __linux__
					int out_n = (int)av_rescale_rnd(
						swr_get_delay(swr, actx->sample_rate) + afrm->nb_samples,
						48000, actx->sample_rate, AV_ROUND_UP);
					if (out_n > 0 && out_n <= 16384) {
						int16_t pcm[16384 * 2];
						uint8_t *out_planes[1] = { (uint8_t *)pcm };
						int conv = swr_convert(swr, out_planes, out_n,
								       (const uint8_t **)afrm->extended_data,
								       afrm->nb_samples);
						if (conv > 0 && alsa_write_frames(&alsa, cfg, pcm, (size_t)conv) < 0)
							alsa_close(&alsa);
					}
#endif
				}
			}
		}
		av_packet_unref(pkt);
		if (sep_aidx >= 0 && afmt && actx && swr) {
			if (av_read_frame(afmt, pkt) >= 0) {
				if (pkt->stream_index == sep_aidx && avcodec_send_packet(actx, pkt) == 0) {
					while (avcodec_receive_frame(actx, afrm) == 0 && !g_stop) {
#ifdef __linux__
						int out_n = (int)av_rescale_rnd(
							swr_get_delay(swr, actx->sample_rate) + afrm->nb_samples,
							48000, actx->sample_rate, AV_ROUND_UP);
						if (out_n > 0 && out_n <= 16384) {
							int16_t pcm[16384 * 2];
							uint8_t *out_planes[1] = { (uint8_t *)pcm };
							int conv = swr_convert(swr, out_planes, out_n,
									       (const uint8_t **)afrm->extended_data,
									       afrm->nb_samples);
							if (conv > 0 && alsa_write_frames(&alsa, cfg, pcm, (size_t)conv) < 0)
								alsa_close(&alsa);
						}
#endif
					}
				}
				av_packet_unref(pkt);
			}
		}
	}
	if (!first_frame && !g_stop && !alarm_preempts(cfg) && !stopped_by_control) {
		write_state(cfg, "ERROR", backend, codec_name, last_w, last_h, 0, pos_s, dur_s,
			    "Strumień nie dostarczył klatek wideo");
		goto fail;
	}
	rc = 0;
	write_state(cfg, "STOPPED", backend, codec_name, last_w, last_h, 0, pos_s, dur_s,
		    alarm_preempts(cfg) ? "Zatrzymano dla budzika" : "Zatrzymano");
fail:
#ifdef __linux__
	alsa_close(&alsa);
#endif
	av_frame_free(&afrm);
	av_frame_free(&vfrm);
	av_packet_free(&pkt);
	swr_free(&swr);
	avcodec_free_context(&actx);
	avcodec_free_context(&vctx);
	if (fmt) avformat_close_input(&fmt);
	if (afmt) avformat_close_input(&afmt);
	if (gv_avio) {
		av_freep(&gv_avio->buffer);
		avio_context_free(&gv_avio);
	}
	if (agv_avio) {
		av_freep(&agv_avio->buffer);
		avio_context_free(&agv_avio);
	}
	avio_closep(&gv.inner);
	avio_closep(&agv.inner);
	pd10_media_frame_writer_close(&fw);
	pd10_vcodec_engine_close(&eng);
	return rc;
}
#endif

static int run_selftest(const struct video_cfg *cfg, const char *auth_hdr)
{
	struct pd10_vcodec_engine eng;
	struct pd10_media_frame_writer fw;
	pd10_vcodec_engine_init(&eng);
	if (pd10_media_frame_writer_open(&fw, cfg->frame_path) != 0) {
		pd10_vcodec_engine_close(&eng);
		return 2;
	}
	/* Synthesize a 64x36 pure-red BT.601 I420 frame (Y=81, U=90, V=240). */
	const uint32_t sw = 64U, sh = 36U;
	uint8_t y[64 * 36], u[32 * 18], v[32 * 18];
	memset(y, 81, sizeof(y));
	memset(u, 90, sizeof(u));
	memset(v, 240, sizeof(v));
	int used_hw = pd10_media_frame_publish_i420(&fw, &eng, y, u, v, sw, sw / 2U, sw / 2U,
						    sw, sh, PD10_MEDIA_FRAME_FLAG_LIVE);
	write_state(cfg, "PLAYING", used_hw ? "MDP_HW" : "CPU", "selftest",
		    sw, sh, 30U, 12, 120, auth_hdr && auth_hdr[0] ? "AUTH_LOADED" : "OK");
	int arg = 0;
	enum ctrl_action act = poll_ctrl(cfg->ctrl_path, &arg);
	printf("PD10_VIDEO_SELFTEST=PASS BACKEND=%s SEQ=%u CTRL=%d ARG=%d AUTH_LEN=%zu\n",
	       used_hw ? "MDP_HW" : "CPU", (unsigned)fw.seq, (int)act, arg,
	       auth_hdr ? strlen(auth_hdr) : (size_t)0);
	pd10_media_frame_writer_close(&fw);
	pd10_vcodec_engine_close(&eng);
	return (used_hw < 0) ? 3 : 0;
}

int main(int argc, char **argv)
{
	struct video_cfg cfg;
	memset(&cfg, 0, sizeof(cfg));
	cfg.owner = "media";
	cfg.kind = "video";
	cfg.title = "";
	cfg.frame_path = "/run/pd10/media-frame.raw";
	cfg.state_path = "/run/pd10/media-state.txt";
	cfg.ctrl_path = "/run/pd10/media-ctrl.txt";
	cfg.pcm_lock = "/run/pd10/pcm-owner.lock";
	cfg.alarm_prio = "/run/pd10/alarm-pcm-priority";

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--selftest")) cfg.selftest = 1;
		else if (!strcmp(argv[i], "--owner") && i + 1 < argc) cfg.owner = argv[++i];
		else if (!strcmp(argv[i], "--kind") && i + 1 < argc) cfg.kind = argv[++i];
		else if (!strcmp(argv[i], "--url") && i + 1 < argc) cfg.url = argv[++i];
		else if (!strcmp(argv[i], "--title") && i + 1 < argc) cfg.title = argv[++i];
		else if (!strcmp(argv[i], "--ua") && i + 1 < argc) cfg.user_agent = argv[++i];
		else if (!strcmp(argv[i], "--audio-url") && i + 1 < argc) cfg.audio_url = argv[++i];
		else if (!strcmp(argv[i], "--auth-file") && i + 1 < argc) cfg.auth_file = argv[++i];
		else if (!strcmp(argv[i], "--frame") && i + 1 < argc) cfg.frame_path = argv[++i];
		else if (!strcmp(argv[i], "--state") && i + 1 < argc) cfg.state_path = argv[++i];
		else if (!strcmp(argv[i], "--ctrl") && i + 1 < argc) cfg.ctrl_path = argv[++i];
		else if (!strcmp(argv[i], "--pcm-lock") && i + 1 < argc) cfg.pcm_lock = argv[++i];
		else if (!strcmp(argv[i], "--alarm-prio") && i + 1 < argc) cfg.alarm_prio = argv[++i];
	}

	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_term;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sa.sa_handler = on_usr1;
	sigaction(SIGUSR1, &sa, NULL);

	char auth_hdr[384] = "";
	if (cfg.auth_file) (void)read_auth_file_once(cfg.auth_file, auth_hdr, sizeof(auth_hdr));

	int rc;
	if (cfg.selftest) {
		rc = run_selftest(&cfg, auth_hdr);
	} else if (!cfg.url || !cfg.url[0]) {
		write_state(&cfg, "ERROR", "CPU", "none", 0, 0, 0, 0, 0, "Brak URL strumienia");
		rc = 2;
	} else {
#ifdef PD10_VIDEO_HAVE_FFMPEG
		rc = run_ffmpeg_player(&cfg, auth_hdr);
#else
		write_state(&cfg, "ERROR", "CPU", "none", 0, 0, 0, 0, 0, "Brak dekodera FFmpeg w tym buildzie");
		rc = 3;
#endif
	}
	secure_zero(auth_hdr, sizeof(auth_hdr));
	return rc;
}
