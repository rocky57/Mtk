/* SPDX-License-Identifier: GPL-2.0-only */
/* Generic PD10 multimedia parent hub for nano-net.
 * One shared stream controller for ALL apps (YouTube, Home Assistant cameras,
 * local files, future intercom/LAN streams). Manages at most 1 active /bin/pd10-video
 * child, handles auth headers via 0600 private files (never argv), and yields
 * immediately when the offline alarm activates. */
#ifndef PD10_MEDIA_HUB_H
#define PD10_MEDIA_HUB_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

static pid_t media_stream_job = 0;
static char media_stream_owner[32] = "";

static int media_hub_safe_token(const char *s, size_t max_len)
{
	if (!s || !s[0]) return 0;
	size_t n = 0;
	for (; s[n]; n++) {
		unsigned char c = (unsigned char)s[n];
		if (n >= max_len) return 0;
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '_' || c == '-'))
			return 0;
	}
	return 1;
}

static int media_hub_url_ok(const char *u)
{
	if (!u || !u[0]) return 0;
	if (strncmp(u, "http://", 7) != 0 && strncmp(u, "https://", 8) != 0 &&
	    strncmp(u, "rtsp://", 7) != 0 && strncmp(u, "/", 1) != 0)
		return 0;
	if (strstr(u, "..")) return 0;
	for (const char *p = u; *p; p++) {
		unsigned char c = (unsigned char)*p;
		if (c < 0x20U || c == 0x7fU || c == '"' || c == '\'') return 0;
	}
	return strlen(u) < 2560U;
}

static int media_hub_write_atomic(const char *dir, const char *name,
				  const char *data, mode_t mode)
{
	char tmp[PATH_MAX], dst[PATH_MAX];
	if (!dir || !name || !data) return -1;
	if (snprintf(dst, sizeof(dst), "%s/%s", dir, name) >= (int)sizeof(dst)) return -1;
	if (snprintf(tmp, sizeof(tmp), "%s/.%s.tmp.%ld", dir, name, (long)getpid()) >= (int)sizeof(tmp))
		return -1;
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, mode);
	if (fd < 0) return -1;
	size_t len = strlen(data), off = 0;
	while (off < len) {
		ssize_t w = write(fd, data + off, len - off);
		if (w <= 0) { close(fd); unlink(tmp); return -1; }
		off += (size_t)w;
	}
	close(fd);
	if (rename(tmp, dst) != 0) { unlink(tmp); return -1; }
	return 0;
}

static void media_hub_write_state(const char *dir, const char *state,
				  const char *owner, const char *kind,
				  const char *title, const char *msg)
{
	char buf[768];
	snprintf(buf, sizeof(buf),
		 "STATE=%s\nOWNER=%s\nKIND=%s\nTITLE=%.120s\nBACKEND=CPU\nCODEC=none\n"
		 "W=0\nH=0\nFPS=0\nPOS_S=0\nDUR_S=0\nMSG=%.160s\n",
		 state ? state : "STOPPED",
		 owner ? owner : "media",
		 kind ? kind : "video",
		 title ? title : "",
		 msg ? msg : "");
	(void)media_hub_write_atomic(dir, "media-state.txt", buf, 0644);
}

/* Helper callable from any worker subprocess (YT, HA, future apps) to ask the
 * parent nano-net loop to start playback via the single shared /bin/pd10-video. */
static int media_hub_ticket_ua_ok(const char *ua)
{
	if (!ua || strlen(ua) >= 180) return 0;
	for (; *ua; ua++) if ((unsigned char)*ua < 32 || (unsigned char)*ua >= 127) return 0;
	return 1;
}

static int media_hub_ticket_audio_ok(const char *url)
{
	return url && (!url[0] || (media_hub_url_ok(url) &&
		(!strncmp(url, "https://", 8) || !strncmp(url, "http://", 7))));
}

static int media_hub_request_play_ex(const char *dir, const char *owner,
				  const char *kind, const char *url,
				  const char *title, const char *auth_hdr,
                                  const char *ua, const char *audio)
{
	if (!dir || !media_hub_safe_token(owner, 24) || !media_hub_safe_token(kind, 16) ||
	    !media_hub_url_ok(url))
		return -1;
	if ((ua && !media_hub_ticket_ua_ok(ua)) || (audio && !media_hub_ticket_audio_ok(audio)))
		return -1;
	int has_auth = 0;
	if (auth_hdr && auth_hdr[0]) {
		char abuf[384];
		snprintf(abuf, sizeof(abuf), "%.380s\n", auth_hdr);
		if (media_hub_write_atomic(dir, "media-auth.secret", abuf, 0600) != 0)
			return -1;
		has_auth = 1;
	} else {
		char ap[PATH_MAX];
		if (snprintf(ap, sizeof(ap), "%s/media-auth.secret", dir) < (int)sizeof(ap))
			unlink(ap);
	}
	char req[5600], safe_title[161];
	snprintf(safe_title, sizeof(safe_title), "%.160s", title ? title : "");
	for (char *p = safe_title; *p; p++)
		if ((unsigned char)*p < 32 || (unsigned char)*p == 127) *p = ' ';
	int n = snprintf(req, sizeof(req), "play\n%s\n%s\n%s\n%s\n%d\n%s\n%s\n",
			 owner, kind, url, safe_title, has_auth, ua ? ua : "", audio ? audio : "");
	if (n < 0 || (size_t)n >= sizeof(req)) return -1;
	return media_hub_write_atomic(dir, "media-request.txt", req, 0600);
}

static int media_hub_request_play(const char *dir, const char *owner,
				 const char *kind, const char *url,
				 const char *title, const char *auth_hdr)
{
	return media_hub_request_play_ex(dir, owner, kind, url, title, auth_hdr, NULL, NULL);
}

static __attribute__((unused)) int media_hub_request_cmd(const char *dir, const char *cmd, const char *arg)
{
	if (!dir || !cmd || !cmd[0]) return -1;
	char req[160];
	if (arg && arg[0]) snprintf(req, sizeof(req), "%s %.48s\n", cmd, arg);
	else snprintf(req, sizeof(req), "%s\n", cmd);
	return media_hub_write_atomic(dir, "media-request.txt", req, 0600);
}

static void media_hub_stop(const char *dir)
{
	if (media_stream_job > 0) {
		kill(media_stream_job, SIGTERM);
		int st = 0;
		for (int i = 0; i < 15; i++) {
			if (waitpid(media_stream_job, &st, WNOHANG) != 0) {
				media_stream_job = 0;
				break;
			}
			struct timespec ts = { 0, 20000000L };
			(void)nanosleep(&ts, NULL);
		}
		if (media_stream_job > 0) {
			kill(media_stream_job, SIGKILL);
			while (waitpid(media_stream_job, &st, 0) < 0 && errno == EINTR) {}
			media_stream_job = 0;
		}
	}
	media_stream_owner[0] = 0;
	if (dir) {
		char p[PATH_MAX];
		if (snprintf(p, sizeof(p), "%s/media-auth.secret", dir) < (int)sizeof(p))
			unlink(p);
		if (snprintf(p, sizeof(p), "%s/media-ctrl.txt", dir) < (int)sizeof(p))
			unlink(p);
	}
}

static int media_hub_start_child(const char *dir, int listener, int active_client,
				 int test_mode, const char *owner, const char *kind,
				 const char *url, const char *title, int has_auth,
                                 const char *ua, const char *audio)
{
	media_hub_stop(dir);
	char bin[PATH_MAX];
	if (test_mode) {
		if (snprintf(bin, sizeof(bin), "%s/pd10-video-mock", dir) >= (int)sizeof(bin))
			return -1;
	} else {
		static const char *const cands[3] = {
			"/run/pd10/ota/pd10-video",
			"/var/lib/pd10-ota/active/pd10-video",
			"/bin/pd10-video"
		};
		snprintf(bin, sizeof(bin), "/bin/pd10-video");
		for (int i = 0; i < 3; i++) {
			if (access(cands[i], X_OK) == 0) {
				snprintf(bin, sizeof(bin), "%s", cands[i]);
				break;
			}
		}
	}
	if (access(bin, X_OK) != 0) {
		media_hub_write_state(dir, "ERROR", owner, kind, title,
				      "Brak /bin/pd10-video w tym obrazie systemu");
		return -1;
	}
	char fpath[PATH_MAX], spath[PATH_MAX], cpath[PATH_MAX], lpath[PATH_MAX], apath[PATH_MAX], authp[PATH_MAX], vlogp[PATH_MAX];
	if (snprintf(fpath, sizeof(fpath), "%s/media-frame.raw", dir) >= (int)sizeof(fpath) ||
	    snprintf(spath, sizeof(spath), "%s/media-state.txt", dir) >= (int)sizeof(spath) ||
	    snprintf(cpath, sizeof(cpath), "%s/media-ctrl.txt", dir) >= (int)sizeof(cpath) ||
	    snprintf(lpath, sizeof(lpath), "%s/pcm-owner.lock", dir) >= (int)sizeof(lpath) ||
	    snprintf(apath, sizeof(apath), "%s/alarm-pcm-priority", dir) >= (int)sizeof(apath) ||
	    snprintf(authp, sizeof(authp), "%s/media-auth.secret", dir) >= (int)sizeof(authp) ||
	    snprintf(vlogp, sizeof(vlogp), "%s/media-video.log", dir) >= (int)sizeof(vlogp))
		return -1;

	media_hub_write_state(dir, "BUFFERING", owner, kind, title, "Uruchamianie strumienia...");
	pid_t child = fork();
	if (child == 0) {
		if (listener >= 0) close(listener);
		if (active_client >= 0) close(active_client);
		int lfd = open(vlogp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
		if (lfd >= 0) {
			dup2(lfd, 2);
			if (lfd > 2) close(lfd);
		}
		const char *argv[28];
		int n = 0;
		argv[n++] = bin;
		argv[n++] = "--owner"; argv[n++] = owner;
		argv[n++] = "--kind"; argv[n++] = kind;
		argv[n++] = "--url"; argv[n++] = url;
		argv[n++] = "--title"; argv[n++] = title ? title : "";
		argv[n++] = "--frame"; argv[n++] = fpath;
		argv[n++] = "--state"; argv[n++] = spath;
		argv[n++] = "--ctrl"; argv[n++] = cpath;
		argv[n++] = "--pcm-lock"; argv[n++] = lpath;
		argv[n++] = "--alarm-prio"; argv[n++] = apath;
		if (has_auth) { argv[n++] = "--auth-file"; argv[n++] = authp; }
		if (ua && *ua) { argv[n++] = "--ua"; argv[n++] = ua; }
		if (audio && *audio) { argv[n++] = "--audio-url"; argv[n++] = audio; }
		argv[n] = NULL;
		execv(bin, (char *const *)argv);
		_exit(127);
	}
	if (child < 0) {
		media_hub_write_state(dir, "ERROR", owner, kind, title, "Nie można uruchomić odtwarzacza");
		return -1;
	}
	media_stream_job = child;
	snprintf(media_stream_owner, sizeof(media_stream_owner), "%.31s", owner);
	return 0;
}

static char *media_hub_next_line(char **cur)
{
	if (!cur || !*cur || !**cur) return NULL;
	char *s = *cur;
	char *nl = strchr(s, '\n');
	if (nl) { *nl = 0; *cur = nl + 1; } else *cur = s + strlen(s);
	size_t n = strlen(s);
	while (n && s[n - 1] == '\r') s[--n] = 0;
	return s;
}

static void media_hub_poll_requests(const char *dir, int listener, int active_client,
				    int test_mode, int alarm_active)
{
	char rpath[PATH_MAX];
	if (!dir || snprintf(rpath, sizeof(rpath), "%s/media-request.txt", dir) >= (int)sizeof(rpath))
		return;
	int fd = open(rpath, O_RDONLY | O_NOFOLLOW);
	if (fd < 0) return;
	char buf[5600];
	ssize_t n = read(fd, buf, sizeof(buf) - 1U);
	close(fd);
	unlink(rpath);
	if (n <= 0) return;
	buf[n] = 0;
	char *cur = buf;
	char *cmd = media_hub_next_line(&cur);
	if (!cmd || !cmd[0]) return;
	if (!strcmp(cmd, "stop")) {
		media_hub_stop(dir);
		int keep_err = 0;
		char spath[PATH_MAX], sbuf[32];
		if (snprintf(spath, sizeof(spath), "%s/media-state.txt", dir) < (int)sizeof(spath)) {
			int sfd = open(spath, O_RDONLY | O_NOFOLLOW);
			if (sfd >= 0) {
				ssize_t sn = read(sfd, sbuf, sizeof(sbuf) - 1U);
				close(sfd);
				if (sn > 0) {
					sbuf[sn] = 0;
					if (!strncmp(sbuf, "STATE=ERROR", 11)) keep_err = 1;
				}
			}
		}
		if (!keep_err)
			media_hub_write_state(dir, "STOPPED", "media", "video", "", "Zatrzymano");
		return;
	}
	if (!strcmp(cmd, "pause") || !strcmp(cmd, "resume") ||
	    !strncmp(cmd, "seek ", 5) || !strncmp(cmd, "seek_abs ", 9)) {
		if (media_stream_job > 0) {
			char cbuf[96];
			snprintf(cbuf, sizeof(cbuf), "%.90s\n", cmd);
			(void)media_hub_write_atomic(dir, "media-ctrl.txt", cbuf, 0600);
		}
		return;
	}
	if (!strcmp(cmd, "play")) {
		char *owner = media_hub_next_line(&cur);
		char *kind = media_hub_next_line(&cur);
		char *url = media_hub_next_line(&cur);
		char *title = media_hub_next_line(&cur);
		char *has_auth_s = media_hub_next_line(&cur);
		char *ua = media_hub_next_line(&cur);
		char *audio = media_hub_next_line(&cur);
		if (alarm_active) {
			media_hub_write_state(dir, "STOPPED", owner ? owner : "media",
					      kind ? kind : "video", title ? title : "",
					      "Budzik ma priorytet");
			return;
		}
		if (!media_hub_safe_token(owner, 24) || !media_hub_safe_token(kind, 16) ||
		    !media_hub_url_ok(url) || (ua && !media_hub_ticket_ua_ok(ua)) ||
		    (audio && !media_hub_ticket_audio_ok(audio))) {
			media_hub_write_state(dir, "ERROR", "media", "video", "",
					      "Nieprawidłowy adres strumienia");
			return;
		}
		int has_auth = (has_auth_s && has_auth_s[0] == '1') ? 1 : 0;
		(void)media_hub_start_child(dir, listener, active_client, test_mode,
					    owner, kind, url, title ? title : "", has_auth, ua, audio);
	}
}

static __attribute__((unused)) int media_hub_handle_reap(pid_t p, int st, const char *dir)
{
	if (p <= 0 || p != media_stream_job) return 0;
	media_stream_job = 0;
	if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) {
		char path[PATH_MAX], prefix[64], state[96] = "";
		const char *owner = media_stream_owner[0] ? media_stream_owner : "media";
		snprintf(prefix, sizeof(prefix), "STATE=ERROR\nOWNER=%s\n", owner);
		if (snprintf(path, sizeof(path), "%s/media-state.txt", dir) < (int)sizeof(path)) {
			int fd = open(path, O_RDONLY | O_NOFOLLOW);
			if (fd >= 0) {
				ssize_t n = read(fd, state, sizeof(state) - 1);
				if (n > 0) state[n] = 0;
				close(fd);
			}
		}
		if (strncmp(state, prefix, strlen(prefix)))
			media_hub_write_state(dir, "ERROR", owner, "video", "", "Odtwarzacz zakończył działanie");
	}
	media_stream_owner[0] = 0;
	return 1;
}

#endif /* PD10_MEDIA_HUB_H */
