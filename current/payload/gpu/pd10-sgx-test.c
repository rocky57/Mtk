/* SPDX-License-Identifier: GPL-2.0-only */
/* Static DRM render-node + Stage-5b GPU submit self-test for MT6575 SGX531.
 * Verifies /dev/dri/renderD128 VERSION, GET_PARAM, GEM BO_CREATE (28-bit BIF VA),
 * DRM_IOCTL_PD10_SGX_SUBMIT (hardware USSE ST -> BIF MMU -> GEM BO), BO_READ pixel
 * readback, and GEM_CLOSE cleanup. Pass --fb on PD10 to render and blit a 128x128
 * SGX531 hardware-generated RGB565 test card onto /dev/fb0. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/fb.h>
#include <poll.h>
#include <sys/mman.h>
#endif
#include "../module/pd10-sgx-uapi.h"
#include "sgx-faza3-shaders.h"
#include "pd10-sgx-gles2.c"

struct pd10_drm_version {
	int version_major;
	int version_minor;
	int version_patchlevel;
	size_t name_len;
	char *name;
	size_t date_len;
	char *date;
	size_t desc_len;
	char *desc;
};

struct pd10_drm_gem_close {
	uint32_t handle;
	uint32_t pad;
};

#define PD10_DRM_IOCTL_VERSION   _IOWR('d', 0x00, struct pd10_drm_version)
#define PD10_DRM_IOCTL_GEM_CLOSE _IOW('d', 0x09, struct pd10_drm_gem_close)

struct pd10_drm_mode_modeinfo {
	uint32_t clock;
	uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
	uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
	uint32_t vrefresh, flags, type;
	char name[32];
};

struct pd10_drm_mode_card_res {
	uint64_t fb_id_ptr, crtc_id_ptr, connector_id_ptr, encoder_id_ptr;
	uint32_t count_fbs, count_crtcs, count_connectors, count_encoders;
	uint32_t min_width, max_width, min_height, max_height;
};

struct pd10_drm_mode_get_connector {
	uint64_t encoders_ptr, modes_ptr, props_ptr, prop_values_ptr;
	uint32_t count_modes, count_props, count_encoders;
	uint32_t encoder_id, connector_id, connector_type, connector_type_id;
	uint32_t connection, mm_width, mm_height, subpixel, pad;
};

struct pd10_drm_mode_crtc {
	uint64_t set_connectors_ptr;
	uint32_t count_connectors, crtc_id, fb_id, x, y, gamma_size, mode_valid;
	struct pd10_drm_mode_modeinfo mode;
};

struct pd10_drm_mode_crtc_page_flip {
	uint32_t crtc_id, fb_id, flags, reserved;
	uint64_t user_data;
};

struct pd10_drm_mode_create_dumb {
	uint32_t height, width, bpp, flags, handle, pitch;
	uint64_t size;
};

struct pd10_drm_mode_map_dumb {
	uint32_t handle, pad;
	uint64_t offset;
};

struct pd10_drm_mode_destroy_dumb {
	uint32_t handle;
};

struct pd10_drm_mode_fb_cmd2 {
	uint32_t fb_id, width, height, pixel_format, flags;
	uint32_t handles[4], pitches[4], offsets[4];
	uint64_t modifier[4];
};

struct pd10_drm_prime_handle {
	uint32_t handle;
	uint32_t flags;
	int32_t fd;
};

#define PD10_DRM_IOCTL_PRIME_HANDLE_TO_FD _IOWR('d', 0x2d, struct pd10_drm_prime_handle)
#define PD10_DRM_IOCTL_PRIME_FD_TO_HANDLE _IOWR('d', 0x2e, struct pd10_drm_prime_handle)
#define PD10_DRM_IOCTL_MODE_GETRESOURCES _IOWR('d', 0xA0, struct pd10_drm_mode_card_res)
#define PD10_DRM_IOCTL_MODE_SETCRTC      _IOWR('d', 0xA2, struct pd10_drm_mode_crtc)
#define PD10_DRM_IOCTL_MODE_GETCONNECTOR _IOWR('d', 0xA7, struct pd10_drm_mode_get_connector)
#define PD10_DRM_IOCTL_MODE_RMFB         _IOWR('d', 0xAF, unsigned int)
#define PD10_DRM_IOCTL_MODE_PAGE_FLIP    _IOWR('d', 0xB0, struct pd10_drm_mode_crtc_page_flip)
#define PD10_DRM_IOCTL_MODE_CREATE_DUMB  _IOWR('d', 0xB2, struct pd10_drm_mode_create_dumb)
#define PD10_DRM_IOCTL_MODE_MAP_DUMB     _IOWR('d', 0xB3, struct pd10_drm_mode_map_dumb)
#define PD10_DRM_IOCTL_MODE_DESTROY_DUMB _IOWR('d', 0xB4, struct pd10_drm_mode_destroy_dumb)
#define PD10_DRM_IOCTL_MODE_ADDFB2       _IOWR('d', 0xB8, struct pd10_drm_mode_fb_cmd2)
#define PD10_DRM_FORMAT_RGB565           0x36314752U
#define PD10_DRM_FORMAT_XRGB8888         0x34325258U

static int run_kms_xr24_prime_test(void)
{
#ifndef __linux__
	printf("KMS_XR24_PRIME_TEST=SKIP REASON=non-linux\n");
	return 0;
#else
	struct drm_pd10_sgx_bo_create bo;
	struct pd10_drm_prime_handle exp_h, imp_h;
	struct pd10_drm_mode_fb_cmd2 fb;
	struct pd10_drm_gem_close cl;
	int rfd = -1, cfd = -1, pfd = -1, rc = 1, saved_err = 0;
	const char *stage = "open_render";

	memset(&bo, 0, sizeof bo);
	memset(&exp_h, 0, sizeof exp_h);
	memset(&imp_h, 0, sizeof imp_h);
	memset(&fb, 0, sizeof fb);
	rfd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
	if (rfd < 0) { saved_err = errno; goto out; }
	stage = "bo_create";
	bo.size = 1024U * 600U * 4U;
	if (ioctl(rfd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0 || !bo.handle) {
		saved_err = errno; goto out;
	}
	stage = "prime_export";
	exp_h.handle = bo.handle;
	exp_h.flags = O_CLOEXEC | O_RDWR;
	if (ioctl(rfd, PD10_DRM_IOCTL_PRIME_HANDLE_TO_FD, &exp_h) != 0 || exp_h.fd < 0) {
		saved_err = errno; goto out;
	}
	pfd = exp_h.fd;
	stage = "open_card0";
	cfd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (cfd < 0) { saved_err = errno; goto out; }
	stage = "prime_import";
	imp_h.fd = pfd;
	if (ioctl(cfd, PD10_DRM_IOCTL_PRIME_FD_TO_HANDLE, &imp_h) != 0 || !imp_h.handle) {
		saved_err = errno; goto out;
	}
	stage = "addfb2_xr24";
	fb.width = 1024U;
	fb.height = 600U;
	fb.pixel_format = PD10_DRM_FORMAT_XRGB8888;
	fb.handles[0] = imp_h.handle;
	fb.pitches[0] = 1024U * 4U;
	if (ioctl(cfd, PD10_DRM_IOCTL_MODE_ADDFB2, &fb) != 0 || !fb.fb_id) {
		saved_err = errno; goto out;
	}
	rc = 0;
out:
	if (fb.fb_id && cfd >= 0) {
		unsigned int fid = fb.fb_id;
		(void)ioctl(cfd, PD10_DRM_IOCTL_MODE_RMFB, &fid);
	}
	if (imp_h.handle && cfd >= 0) {
		memset(&cl, 0, sizeof cl); cl.handle = imp_h.handle;
		(void)ioctl(cfd, PD10_DRM_IOCTL_GEM_CLOSE, &cl);
	}
	if (pfd >= 0) close(pfd);
	if (cfd >= 0) close(cfd);
	if (bo.handle && rfd >= 0) {
		memset(&cl, 0, sizeof cl); cl.handle = bo.handle;
		(void)ioctl(rfd, PD10_DRM_IOCTL_GEM_CLOSE, &cl);
	}
	if (rfd >= 0) close(rfd);
	if (rc == 0)
		printf("KMS_XR24_PRIME_TEST=PASS BO_VA=0x%08x DMA=0x%08x IMP_HND=%u FB_ID=%u\n",
		       (unsigned)bo.gpu_va, (unsigned)bo.dma_addr,
		       (unsigned)imp_h.handle, (unsigned)fb.fb_id);
	else
		printf("KMS_XR24_PRIME_TEST=FAIL STAGE=%s ERRNO=%d\n", stage, saved_err);
	return rc;
#endif
}

static int run_kms_test(void)
{
#ifndef __linux__
	printf("KMS_FLIP_TEST=SKIP REASON=non-linux\n");
	return 0;
#else
	struct pd10_drm_mode_card_res res;
	struct pd10_drm_mode_get_connector conn;
	struct pd10_drm_mode_modeinfo modes[4];
	struct pd10_drm_mode_create_dumb dumb[2];
	struct pd10_drm_mode_map_dumb map;
	struct pd10_drm_mode_fb_cmd2 fb[2];
	struct pd10_drm_mode_crtc crtc;
	struct pd10_drm_mode_crtc_page_flip pf;
	struct timespec t0, t1;
	uint32_t crtcs[4], conns[4], encs[4], fb_ids[4];
	void *ptrs[2] = { NULL, NULL };
	int fd, i, rc = 1, saved_err = 0;
	const char *stage = "open";
	long flip_us = 0;

	memset(&res, 0, sizeof res);
	memset(&conn, 0, sizeof conn);
	fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		printf("KMS_FLIP_TEST=FAIL STAGE=%s ERRNO=%d\n", stage, errno);
		return 1;
	}
	res.fb_id_ptr = (uint64_t)(uintptr_t)fb_ids;
	res.crtc_id_ptr = (uint64_t)(uintptr_t)crtcs;
	res.connector_id_ptr = (uint64_t)(uintptr_t)conns;
	res.encoder_id_ptr = (uint64_t)(uintptr_t)encs;
	res.count_fbs = 4U;
	res.count_crtcs = 4U;
	res.count_connectors = 4U;
	res.count_encoders = 4U;
	stage = "getresources";
	if (ioctl(fd, PD10_DRM_IOCTL_MODE_GETRESOURCES, &res) != 0 ||
	    res.count_crtcs == 0U || res.count_connectors == 0U) {
		saved_err = errno;
		goto fail;
	}

	memset(modes, 0, sizeof modes);
	conn.connector_id = conns[0];
	conn.modes_ptr = (uint64_t)(uintptr_t)modes;
	conn.count_modes = 4U;
	stage = "getconnector";
	if (ioctl(fd, PD10_DRM_IOCTL_MODE_GETCONNECTOR, &conn) != 0 ||
	    conn.count_modes == 0U) {
		saved_err = errno;
		goto fail;
	}

	memset(dumb, 0, sizeof dumb);
	memset(fb, 0, sizeof fb);
	for (i = 0; i < 2; i++) {
		dumb[i].width = modes[0].hdisplay;
		dumb[i].height = modes[0].vdisplay;
		dumb[i].bpp = 16U;
		stage = "create_dumb";
		if (ioctl(fd, PD10_DRM_IOCTL_MODE_CREATE_DUMB, &dumb[i]) != 0) {
			saved_err = errno;
			goto cleanup;
		}
		memset(&map, 0, sizeof map);
		map.handle = dumb[i].handle;
		stage = "map_dumb";
		if (ioctl(fd, PD10_DRM_IOCTL_MODE_MAP_DUMB, &map) != 0) {
			saved_err = errno;
			goto cleanup;
		}
		stage = "mmap";
		ptrs[i] = mmap(NULL, (size_t)dumb[i].size, PROT_READ | PROT_WRITE,
			       MAP_SHARED, fd, (off_t)map.offset);
		if (ptrs[i] == MAP_FAILED) {
			saved_err = errno;
			ptrs[i] = NULL;
			goto cleanup;
		}
		memset(ptrs[i], i ? 0x10 : 0x08, (size_t)dumb[i].size);
		fb[i].width = dumb[i].width;
		fb[i].height = dumb[i].height;
		fb[i].pixel_format = PD10_DRM_FORMAT_RGB565;
		fb[i].handles[0] = dumb[i].handle;
		fb[i].pitches[0] = dumb[i].pitch;
		stage = "addfb2";
		if (ioctl(fd, PD10_DRM_IOCTL_MODE_ADDFB2, &fb[i]) != 0) {
			saved_err = errno;
			goto cleanup;
		}
	}

	memset(&crtc, 0, sizeof crtc);
	crtc.set_connectors_ptr = (uint64_t)(uintptr_t)&conns[0];
	crtc.count_connectors = 1U;
	crtc.crtc_id = crtcs[0];
	crtc.fb_id = fb[0].fb_id;
	crtc.mode_valid = 1U;
	crtc.mode = modes[0];
	stage = "setcrtc";
	if (ioctl(fd, PD10_DRM_IOCTL_MODE_SETCRTC, &crtc) != 0) {
		saved_err = errno;
		goto cleanup;
	}

	(void)clock_gettime(CLOCK_MONOTONIC, &t0);
	for (i = 0; i < 4; i++) {
		struct pollfd pfd;
		unsigned char evbuf[64];
		int tries, prc;

		memset(&pf, 0, sizeof pf);
		pf.crtc_id = crtcs[0];
		pf.fb_id = fb[(i + 1) & 1].fb_id;
		pf.flags = 1U; /* DRM_MODE_PAGE_FLIP_EVENT */
		stage = "page_flip";
		for (tries = 0; tries < 8; tries++) {
			if (ioctl(fd, PD10_DRM_IOCTL_MODE_PAGE_FLIP, &pf) == 0)
				break;
			if (errno != EBUSY) {
				saved_err = errno;
				goto cleanup;
			}
			{
				struct timespec ts = { 0, 5000000L };
				(void)nanosleep(&ts, NULL);
			}
		}
		if (tries == 8) {
			saved_err = EBUSY;
			goto cleanup;
		}
		pfd.fd = fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		stage = "flip_event";
		prc = poll(&pfd, 1, 200);
		if (prc <= 0 || read(fd, evbuf, sizeof evbuf) < 8) {
			saved_err = (prc == 0) ? ETIMEDOUT : errno;
			goto cleanup;
		}
	}
	(void)clock_gettime(CLOCK_MONOTONIC, &t1);
	flip_us = (long)(((t1.tv_sec - t0.tv_sec) * 1000000L +
			  (t1.tv_nsec - t0.tv_nsec) / 1000L) / 4L);
	rc = 0;

cleanup:
	for (i = 1; i >= 0; i--) {
		if (fb[i].fb_id) {
			unsigned int fid = fb[i].fb_id;
			(void)ioctl(fd, PD10_DRM_IOCTL_MODE_RMFB, &fid);
		}
		if (ptrs[i])
			(void)munmap(ptrs[i], (size_t)dumb[i].size);
		if (dumb[i].handle) {
			struct pd10_drm_mode_destroy_dumb dd;
			dd.handle = dumb[i].handle;
			(void)ioctl(fd, PD10_DRM_IOCTL_MODE_DESTROY_DUMB, &dd);
		}
	}
fail:
	if (rc != 0)
		printf("KMS_FLIP_TEST=FAIL STAGE=%s ERRNO=%d CRTC=%u CONN=%u MODES=%u\n",
		       stage, saved_err, res.count_crtcs, res.count_connectors, conn.count_modes);
	else
		printf("KMS_FLIP_TEST=PASS MODE=%ux%u PITCH=%u FLIPS=4 AVG_US=%ld CRTC=%u CONN=%u\n",
		       modes[0].hdisplay, modes[0].vdisplay, dumb[0].pitch, flip_us,
		       crtcs[0], conns[0]);
	close(fd);
	return rc;
#endif
}

static int close_gem(int fd, uint32_t handle)
{
	struct pd10_drm_gem_close cl;

	memset(&cl, 0, sizeof cl);
	cl.handle = handle;
	return ioctl(fd, PD10_DRM_IOCTL_GEM_CLOSE, &cl);
}

#ifdef __linux__
static int render_fb_card(int drm_fd)
{
	const uint32_t card_w = 128U, card_h = 128U;
	const uint32_t card_bytes = card_w * card_h * 2U; /* 32768 B = 64 submits */
	static uint32_t buf[128U * 128U / 2U];
	struct drm_pd10_sgx_bo_create bo;
	struct drm_pd10_sgx_bo_read rd;
	struct fb_fix_screeninfo fi;
	struct fb_var_screeninfo vi;
	int fbfd;
	void *fb;
	size_t fb_bytes;
	uint32_t row;

	memset(&bo, 0, sizeof bo);
	bo.size = card_bytes;
	if (ioctl(drm_fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0)
		return -1;
	for (row = 0; row < card_h; row += 2U) {
		struct drm_pd10_sgx_submit sub;
		uint32_t blk = (row / 16U) & 1U;

		memset(&sub, 0, sizeof sub);
		sub.out_handle = bo.handle;
		sub.out_offset = row * card_w * 2U;
		sub.dword_count = 128U; /* 2 rows = 256 RGB565 pixels */
		sub.pattern = PD10_SGX_PAT_STRIPES;
		sub.color0 = blk ? 0x07e007e0U : 0xf800f800U; /* green / red */
		sub.color1 = blk ? 0x001f001fU : 0xffe0ffe0U; /* blue / yellow */
		if (ioctl(drm_fd, DRM_IOCTL_PD10_SGX_SUBMIT, &sub) != 0) {
			(void)close_gem(drm_fd, bo.handle);
			return -2;
		}
	}
	memset(&rd, 0, sizeof rd);
	rd.handle = bo.handle;
	rd.offset = 0U;
	rd.size = card_bytes;
	rd.user_ptr = (uint64_t)(uintptr_t)buf;
	if (ioctl(drm_fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd) != 0) {
		(void)close_gem(drm_fd, bo.handle);
		return -3;
	}
	(void)close_gem(drm_fd, bo.handle);

	fbfd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
	if (fbfd < 0)
		return -4;
	if (ioctl(fbfd, FBIOGET_FSCREENINFO, &fi) != 0 ||
	    ioctl(fbfd, FBIOGET_VSCREENINFO, &vi) != 0 ||
	    vi.bits_per_pixel != 16U || vi.xres < card_w || vi.yres < card_h) {
		close(fbfd);
		return -5;
	}
	fb_bytes = (size_t)fi.line_length * vi.yres;
	fb = mmap(NULL, fb_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
	if (fb == MAP_FAILED) {
		close(fbfd);
		return -6;
	}
	{
		uint32_t x0 = (vi.xres - card_w) / 2U;
		uint32_t y0 = (vi.yres - card_h) / 2U;
		uint8_t *dst = (uint8_t *)fb;
		const uint8_t *src = (const uint8_t *)buf;

		for (row = 0; row < card_h; row++)
			memcpy(dst + (size_t)(y0 + row) * fi.line_length + x0 * 2U,
			       src + (size_t)row * card_w * 2U, card_w * 2U);
	}
	munmap(fb, fb_bytes);
	close(fbfd);
	return 0;
}
#endif

static int stage6_dump(int dirfd, const char *name, const uint32_t *pixels)
{
	unsigned char bytes[PD10_SGX_RENDER3D_BYTES / 2U];
	int fd, result;
	FILE *file;
	size_t i;

	for (i = 0; i < sizeof(bytes) / 2U; i++) {
		uint32_t p = pixels[i];
		uint16_t rgb565 = ((p >> 8) & 0xf800U) | ((p >> 5) & 0x07e0U) |
				 ((p >> 3) & 0x001fU);

		bytes[2U * i] = (unsigned char)rgb565;
		bytes[2U * i + 1U] = (unsigned char)(rgb565 >> 8);
	}

	fd = openat(dirfd, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fd < 0)
		return -1;
	file = fdopen(fd, "wb");
	if (!file) {
		close(fd);
		return -1;
	}
	result = fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes) ? 0 : -1;
	if (fclose(file))
		result = -1;
	return result;
}

static unsigned stage6_bad_pixels(const uint32_t *pixels, uint32_t scene)
{
	const uint32_t bg = 0x0000ffU;
	const uint32_t fg = scene == PD10_SGX_RENDER3D_RED ? 0xff0000U : 0x00ff00U;
	const unsigned side = PD10_SGX_RENDER3D_SIDE;
	unsigned x, y, bad = 0;

	for (y = 0; y < side; y++) {
		for (x = 0; x < side; x++) {
			uint32_t pixel = pixels[y * side + x] & 0xffffffU;

			if (scene != PD10_SGX_RENDER3D_CLEAR && x >= 8U && y >= 8U) {
				if (x + y == 63U) {
					bad += pixel != fg && pixel != bg;
					continue;
				}
				if (x + y < 63U) {
					bad += pixel != fg;
					continue;
				}
			}
			bad += pixel != bg;
		}
	}
	return bad;
}

static void stage6_route_probe(int fd, uint32_t handle)
{
	struct drm_pd10_sgx_render3d probe = {
		.out_handle = handle,
		.scene = PD10_SGX_RENDER3D_ROUTE_PROBE,
	};
	int err = 0;

	if (ioctl(fd, DRM_IOCTL_PD10_SGX_RENDER3D, &probe) != 0)
		err = errno;
	printf("STAGE6_ROUTE_PROBE ERRNO=%d EVENT=%08x BIF=%08x/%08x\n",
	       err, probe.event_status, probe.bif_int_stat, probe.bif_fault);
}

static void stage6_bit_probes(int fd, uint32_t handle)
{
	static const char *names[] = {"BIT3_SET", "BIT3_CLEAR", "BIT1_SET", "BIT1_CLEAR"};
	unsigned int i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		struct drm_pd10_sgx_render3d probe = {
			.out_handle = handle,
			.scene = PD10_SGX_RENDER3D_BIT3_SET + i,
		};
		int err = 0;

		if (ioctl(fd, DRM_IOCTL_PD10_SGX_RENDER3D, &probe) != 0)
			err = errno;
		printf("STAGE6_BIT_PROBE %s SCENE=%u ERRNO=%d BIF=%08x/%08x\n",
		       names[i], probe.scene, err, probe.bif_int_stat, probe.bif_fault);
		if (err && err != ETIMEDOUT)
			break;
	}
}

static int stage6_pbe_tile(int fd, uint32_t handle, uint32_t *pixels, unsigned scene)
{
	struct drm_pd10_sgx_render3d render = {
		.out_handle = handle, .scene = scene,
	};
	struct drm_pd10_sgx_bo_read readback = {
		.handle = handle, .size = PD10_SGX_RENDER3D_BYTES,
		.user_ptr = (uint64_t)(uintptr_t)pixels,
	};
	const unsigned pitch = PD10_SGX_RENDER3D_SIDE;
	const unsigned side = PD10_SGX_PBE_TILE_SIDE;
	unsigned x, y, matching = 0, untouched = 0, outside_changed = 0;
	int err = 0;

	if (ioctl(fd, DRM_IOCTL_PD10_SGX_RENDER3D, &render) != 0)
		err = errno;
	printf("STAGE6_TILE_SCENE=%u\n", scene);
	printf("STAGE6_PBE_TILE ERRNO=%d PBE_IRQ=%u EVENT=%08x BIF=%08x/%08x\n",
	       err, render.irq_hits, render.event_status,
	       render.bif_int_stat, render.bif_fault);
	if (err && err != ETIMEDOUT && err != EIO)
		return -1;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_READ, &readback) != 0) {
		perror("Stage 6 PBE tile BO_READ");
		return -1;
	}
	for (y = 0; y < pitch; y++) {
		for (x = 0; x < pitch; x++) {
			uint32_t pixel = pixels[y * pitch + x];

			if (x < side && y < side) {
				matching += (pixel & 0xffffffU) ==
					    (PD10_SGX_PBE_TILE_COLOUR & 0xffffffU);
				untouched += pixel == PD10_SGX_PBE_TILE_FILL;
			} else {
				outside_changed += pixel != PD10_SGX_PBE_TILE_FILL;
			}
		}
	}
	printf("STAGE6_PBE_TILE_READBACK MATCH=%u/%u UNTOUCHED=%u OUTSIDE_CHANGED=%u FIRST=%08x LAST=%08x PIXELS=%s\n",
	       matching, side * side, untouched, outside_changed, pixels[0],
	       pixels[(side - 1) * pitch + side - 1],
	       matching == side * side && !outside_changed ? "PASS" : "FAIL");
	if (err == EIO || outside_changed)
		return -1;
	return err || !render.irq_hits || matching != side * side || outside_changed;
}

static int stage6_sample(int fd, uint32_t handle, unsigned scene, unsigned pair)
{
	struct drm_pd10_sgx_render3d r = {
		.out_handle = handle, .scene = scene, .reserved = {pair, 0},
	};
	int err = ioctl(fd, DRM_IOCTL_PD10_SGX_RENDER3D, &r) ? errno : 0;

	printf("STAGE6_SAMPLE SCENE=%u PAIR=%u HITS=%x ERRNO=%d BIF=%08x/%08x IRQ=%u\n",
	       scene, pair, r.reserved[1], err, r.bif_int_stat, r.bif_fault, r.irq_hits);
	fflush(stdout);
	if (err != ETIMEDOUT || r.bif_fault || (r.bif_int_stat & 0x3fffU) || r.irq_hits)
		return -2;
	switch (r.reserved[1]) {
	case 1: return 0;
	case 2: return 1;
	case 4: return 2;
	case 8: return 3;
	default: return -1;
	}
}

static void stage6_inputs(int fd, uint32_t handle, uint32_t *pixels)
{
	unsigned i, n;
	int calibrated = 1, v;

	for (i = 0; i < 4; i++) {
		v = stage6_sample(fd, handle, PD10_SGX_RENDER3D_CAL, i);
		if (v == -2)
			return;
		if (v != (int)i)
			calibrated = 0;
	}
	printf("STAGE6_CAL=%s\n", calibrated ? "PASS" : "FAIL");
	if (calibrated) {
		for (n = 0; n < 2; n++) {
			uint32_t value = 0, known = 0;

			for (i = 0; i < 16; i++) {
				v = stage6_sample(fd, handle, PD10_SGX_RENDER3D_IN0 + n, i);
				if (v == -2)
					return;
				if (v >= 0) {
					value |= (uint32_t)v << (2 * i);
					known |= 3U << (2 * i);
				}
			}
			printf("STAGE6_IN%u_ESTIMATE=%08x KNOWN=%08x\n", n, value, known);
		}
		v = stage6_sample(fd, handle, PD10_SGX_RENDER3D_FLAGS, 0);
		if (v == -2)
			return;
		printf("STAGE6_IN1_FLAGS BIT2=%d BIT8=%d\n", v < 0 ? -1 : v & 1, v < 0 ? -1 : v >> 1);
	}
	/* Cross-check both polarities using the original single-target probe. */
	for (i = 1; i <= 4; i++) {
		v = stage6_sample(fd, handle, PD10_SGX_RENDER3D_FLAGS, i);
		if (v == -2)
			return;
		printf("STAGE6_FLAG BIT=%u WANT_SET=%u SEEN=%d\n", i <= 2 ? 2U : 8U, i & 1U, v == 0);
	}
	for (i = PD10_SGX_RENDER3D_TASK; i <= PD10_SGX_RENDER3D_REGION; i++) {
		v = stage6_sample(fd, handle, i, 0);
		if (v == -2)
			return;
		if (v != 0)
			calibrated = 0;
	}
	if (calibrated)
		stage6_pbe_tile(fd, handle, pixels, PD10_SGX_RENDER3D_CONTROL);
	else
		puts("STAGE6_CONTROL=SKIP REASON=marker-control");
}

static int prepare_ta(int fd, bool triangle);

static int stage6_test(int fd, const char *directory)
{
	enum { TRIANGLES = 32, DUMP_TRIANGLES = 4 };
	static uint32_t pixels[PD10_SGX_RENDER3D_BYTES / sizeof(uint32_t)];
	struct drm_pd10_sgx_bo_create bo = {.size = sizeof(pixels)};
	int dirfd, failed = 0, tile = -1, clear_ok = 0, busy = 0;
	unsigned i, triangles_ok = 0;

	dirfd = open(directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dirfd < 0) {
		perror(directory);
		return 1;
	}
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0) {
		perror("Stage 6 BO_CREATE");
		close(dirfd);
		return 1;
	}
	for (i = 0; i <= TRIANGLES; i++) {
		uint32_t scene = i == 0 ? PD10_SGX_RENDER3D_CLEAR :
			i % 2 ? PD10_SGX_RENDER3D_RED : PD10_SGX_RENDER3D_GREEN;
		struct drm_pd10_sgx_render3d render = {.out_handle = bo.handle, .scene = scene};
		struct drm_pd10_sgx_bo_read readback = {
			.handle = bo.handle, .size = sizeof(pixels),
			.user_ptr = (uint64_t)(uintptr_t)pixels,
		};
		char name[32];
		unsigned bad, nonzero = 0, j;
		int err = 0;

		if (ioctl(fd, DRM_IOCTL_PD10_SGX_RENDER3D, &render) != 0)
			err = errno;
		printf("STAGE6_SCENE=%u ERRNO=%d PBE_IRQ=%u EVENT=%08x BIF=%08x/%08x\n",
		       scene, err, render.irq_hits, render.event_status,
		       render.bif_int_stat, render.bif_fault);
		if (err && err != ETIMEDOUT && err != EIO) {
			busy = err == EBUSY;
			failed = 1;
			break;
		}
		if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_READ, &readback) != 0) {
			perror("Stage 6 BO_READ");
			failed = 1;
			break;
		}
		for (j = 0; j < sizeof(pixels) / sizeof(pixels[0]); j++)
			nonzero += pixels[j] != 0;
		bad = stage6_bad_pixels(pixels, scene);
		printf("STAGE6_READBACK SCENE=%u NONZERO=%u/%zu BAD_PIXELS=%u\n",
		       scene, nonzero, sizeof(pixels) / sizeof(pixels[0]), bad);
		if (err) {
			if (err == ETIMEDOUT && scene == PD10_SGX_RENDER3D_CLEAR &&
			    nonzero == 0) {
				struct drm_pd10_sgx_render3d probe = {
					.out_handle = bo.handle,
					.scene = PD10_SGX_RENDER3D_EOT_PROBE,
				};
				int probe_err = 0;

				if (ioctl(fd, DRM_IOCTL_PD10_SGX_RENDER3D, &probe) != 0)
					probe_err = errno;
				printf("STAGE6_EOT_PROBE ERRNO=%d PBE_IRQ=%u EVENT=%08x BIF=%08x/%08x\n",
				       probe_err, probe.irq_hits, probe.event_status,
				       probe.bif_int_stat, probe.bif_fault);
				if (probe_err == ETIMEDOUT) {
					struct drm_pd10_sgx_render3d event_probe = {
						.out_handle = bo.handle,
						.scene = PD10_SGX_RENDER3D_EVENT_PROBE,
					};
					int event_err = 0;

					if (ioctl(fd, DRM_IOCTL_PD10_SGX_RENDER3D, &event_probe) != 0)
						event_err = errno;
					printf("STAGE6_PIXEL_EVENT_PROBE ERRNO=%d EVENT=%08x BIF=%08x/%08x\n",
					       event_err, event_probe.event_status,
					       event_probe.bif_int_stat, event_probe.bif_fault);
					if (event_err == ETIMEDOUT) {
						stage6_route_probe(fd, bo.handle);
						stage6_bit_probes(fd, bo.handle);
					}
				}
			}
			failed = 1;
			break;
		}
		if (i <= DUMP_TRIANGLES) {
			if (i == 0)
				strcpy(name, "clear.rgb565");
			else
				snprintf(name, sizeof(name), "triangle-%04u.rgb565", i - 1);
			if (stage6_dump(dirfd, name, pixels) != 0) {
				perror(name);
				failed = 1;
				break;
			}
			printf("STAGE6_FRAME=%s BAD_PIXELS=%u\n", name, bad);
		}
		printf("STAGE6_FRAME_INDEX=%u SCENE=%u BAD_PIXELS=%u PBE_IRQ=%u\n",
		       i, scene, bad, render.irq_hits);
		if (bad || render.irq_hits == 0) {
			failed = 1;
			if (i == 0)
				break;
		} else if (i == 0) {
			clear_ok = 1;
		} else {
			triangles_ok++;
		}
	}
	if (!busy) {
		/* Qualify the PBE write before adding a USSE marker store. */
		tile = stage6_pbe_tile(fd, bo.handle, pixels, PD10_SGX_RENDER3D_NO_MARKER);
		printf("STAGE6_TILE_NO_MARKER=%s\n", tile ? "FAIL" : "PASS");
		if (tile) {
			int diag = stage6_pbe_tile(fd, bo.handle, pixels,
						   PD10_SGX_RENDER3D_PBE_TILE);
			printf("STAGE6_TILE_WITH_MARKER=%s\n", diag ? "FAIL" : "PASS");
		}
	}
	printf("STAGE6_SUMMARY CLEAR_OK=%d TRIANGLES_OK=%u/%u TILE=%s\n",
	       clear_ok, triangles_ok, TRIANGLES, busy ? "SKIP_BUSY" : tile ? "FAIL" : "PASS");
	if (tile) {
		failed = 1;
		for (i = PD10_SGX_RENDER3D_CLEAR_TRIGGER; tile >= 0 && i <= PD10_SGX_RENDER3D_REPEAT_TILE; i++)
			tile = stage6_pbe_tile(fd, bo.handle, pixels, i);
		if (tile > 0)
			stage6_inputs(fd, bo.handle, pixels);
	}
	if (close_gem(fd, bo.handle) != 0)
		failed = 1;
	close(dirfd);
	printf("STAGE6_RENDER_TEST=%s\n", failed ? "FAIL" : "PASS");
	{
		int ta_rc;
		printf("TA_AUTO_RUN=STARTED\n");
		fflush(stdout);
		(void)fsync(STDOUT_FILENO);
		ta_rc = prepare_ta(fd, 1);
		printf("TA_AUTO_RUN=DONE RC=%d\n", ta_rc);
		fflush(stdout);
		(void)fsync(STDOUT_FILENO);
	}
	return failed;
}

/* Validate the b157 triangle encoding with two different extents and
 * arbitrary colours. The top-left rule is unspecified at the diagonal. */
static int stage7(int fd)
{
 struct pd10_sgx_caps caps = {.version=PD10_SGX_ABI};
 struct pd10_sgx_stats stats = {.version=PD10_SGX_ABI};
 struct pd10_sgx_batch b = {.version=PD10_SGX_ABI, .count=2, .jobs={
  {0,0x33cc99,{4,44,44,4,4,4}}, {0,0xff8822,{12,60,60,12,12,12}}
 }};
 uint32_t pixels[4096], pattern[64];
 unsigned i,j;
 if (ioctl(fd,DRM_IOCTL_PD10_SGX_GET_CAPS,&caps) ||
     !(caps.flags & PD10_SGX_CAP_TRI64) || caps.side!=64 || caps.max_jobs<2)
  return 2;
 for (i=0;i<2;i++) {
  struct drm_pd10_sgx_bo_create bo={.size=sizeof pixels};
  if (ioctl(fd,DRM_IOCTL_PD10_SGX_BO_CREATE,&bo)) return 1;
  b.jobs[i].handle=bo.handle;
 }
 for (i=0;i<64;i++) pattern[i]=(i^(i>>3))&1 ? 0xff00ff00 : 0xffff0000;
 struct pd10_sgx_upload up={PD10_SGX_ABI,b.jobs[0].handle,0,sizeof pattern,(uintptr_t)pattern};
 struct drm_pd10_sgx_bo_read rd={.handle=up.handle,.size=sizeof pattern,.user_ptr=(uintptr_t)pixels};
 if (ioctl(fd,DRM_IOCTL_PD10_SGX_BO_WRITE,&up) ||
     ioctl(fd,DRM_IOCTL_PD10_SGX_BO_READ,&rd) || memcmp(pattern,pixels,sizeof pattern)) return 1;
 puts("GEM_UPLOAD=PASS");
 if (ioctl(fd,DRM_IOCTL_PD10_SGX_RENDER_BATCH,&b) || b.completed!=2) return 1;
 for (i=0;i<2;i++) {
  unsigned bad=0,lo=b.jobs[i].xy[0],sum=lo+b.jobs[i].xy[1];
  rd.handle=b.jobs[i].handle;
  rd.size=sizeof pixels;
  if (ioctl(fd,DRM_IOCTL_PD10_SGX_BO_READ,&rd)) return 1;
  for (j=0;j<4096;j++) {
   unsigned x=j%64,y=j/64,c=pixels[j]&0xffffff,fg=b.jobs[i].rgb;
   int inside=x>=lo && y>=lo;
   if (inside && x+y==sum-1) bad+=c!=fg && c!=255;
   else bad+=c!=(inside && x+y<sum-1 ? fg : 255);
  }
  printf("JOB=%u BAD_PIXELS=%u\n",i,bad);
  if (bad || close_gem(fd,rd.handle)) return 1;
 }
 if (ioctl(fd,DRM_IOCTL_PD10_SGX_GET_STATS,&stats) || !stats.last_irq) return 1;
 printf("JOBS=%u FAILURES=%u LAST_IRQ=%u\n",stats.jobs,stats.failures,stats.last_irq);
 /* Only publish a verified frame in volatile storage. */
 int dir=open("/run/pd10",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
 if (dir>=0) {
  if (!stage6_dump(dir,"triangle.tmp",pixels) &&
      !renameat(dir,"triangle.tmp",dir,"triangle.rgb565"))
   puts("GPU_PREVIEW=READY");
  close(dir);
 }
 puts("DYNAMIC_TRIANGLES=PASS");
 return 0;
}

#include <stdlib.h>
#include <time.h>
#include "../home/texture565.h"
/* Each frame is one ISP kick. The CPU never assembles tiles. */
static uint32_t texel(unsigned x,unsigned y)
{
 return 0xff000000U | ((x/16+1)<<16) | ((y/16+1)<<8) |
        (((x/16)^(y/16))&1 ? 0x98 : 0x64);
}

static uint32_t over_rgb(uint32_t src,uint32_t dst,unsigned alpha)
{
 uint32_t v=0;
 for(unsigned i=0;i<24;i+=8)
  v|=((((src>>i)&255)*alpha+((dst>>i)&255)*(255-alpha)+127)/255)<<i;
 return v;
}

static int matches(uint32_t a,uint32_t b,unsigned tolerance)
{
 for(unsigned i=0;i<24;i+=8)
  if(abs((int)((a>>i)&255)-(int)((b>>i)&255))>(int)tolerance)return 0;
 return 1;
}

static int publish_bg(int dir, uint32_t *pixels)
{
 int out=openat(dir,"sgx-wall.tmp",O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
 if(out<0)return 1;
 uint16_t *line=malloc(1024*sizeof *line);
 int ok=line!=NULL;
 for(unsigned y=0;ok&&y<600;y++){
  for(unsigned x=0;x<1024;x++)line[x]=ui565(pixels[y*1024+x]);
  ok=write(out,line,2048)==2048;
 }
 free(line);
 if(close(out)||!ok||renameat(dir,"sgx-wall.tmp",dir,"sgx-wall.rgb565")){
  unlinkat(dir,"sgx-wall.tmp",0);
  return 1;
 }
 return 0;
}

static int frame_run(int fd,int dir,unsigned flags)
{
 const unsigned capacity=1024*608*4+4096;
 struct drm_pd10_sgx_bo_create dst[2]={{.size=capacity},{.size=capacity}};
 struct drm_pd10_sgx_bo_create src={.size=1024*600*4};
 struct pd10_sgx_caps caps={.version=PD10_SGX_ABI};
 uint32_t *pixels=malloc(capacity);
 const char *phase="caps";
 unsigned allocated=0;
 int rc=1;
 if(!pixels||ioctl(fd,DRM_IOCTL_PD10_SGX_GET_CAPS,&caps)||!(caps.flags&PD10_SGX_CAP_FRAME))goto done;
 phase="allocate";
 for(;allocated<2;allocated++)
  if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_CREATE,&dst[allocated]))goto done;
 if((flags&PD10_FRAME_TEXTURE)&&ioctl(fd,DRM_IOCTL_PD10_SGX_BO_CREATE,&src))goto done;
 printf("GEM_BYTES=%u OUTPUT_BUFFERS=2\n",2*capacity+(src.handle?src.size:0));
 static const unsigned solid_sizes[][2] = {
  {64,64}, {128,64}, {128,64}, {64,96}, {128,96},
  {1024,600}, {1024,600}, {1024,600}
 };
 unsigned left_bad=0;
 unsigned frames=flags?4:sizeof(solid_sizes)/sizeof(solid_sizes[0]);
 for(unsigned i=0;i<frames;i++){
  unsigned w=flags?(i==0?128:1024):solid_sizes[i][0];
  unsigned h=flags?(i==0?96:600):solid_sizes[i][1];
  unsigned side=(w<h?w:h)-16,y0=8;
  unsigned x0=(flags?i%2:i==2 || i==6)?w-side-8:8;
  unsigned colour=!flags && (i==1 || i==2)?0x714098:
   i%2?0x176577:0x714098;
  unsigned size=w*((h+15)&~15U)*4+4096;
  unsigned alpha=flags&PD10_FRAME_BLEND?(i==1?0:i==2?255:128):255;
  struct pd10_sgx_frame f={
   .version=PD10_SGX_ABI,.width=w,.height=h,.background=0x161e43,
   .flags=flags,.alpha=alpha,.texture_handle=src.handle,
   .triangle={dst[!flags && i==2 ? 1 : i%2].handle,colour,{x0,y0+side,x0+side,y0,x0,y0}}
  };
  struct drm_pd10_sgx_bo_read rd={.handle=f.triangle.handle,.size=size,.user_ptr=(uintptr_t)pixels};
  struct timespec a,b;
  if(src.handle){
   struct pd10_sgx_upload up={PD10_SGX_ABI,src.handle,0,w*h*4,(uintptr_t)pixels};
   for(unsigned p=0;p<w*h;p++)pixels[p]=texel(p%w,p/w);
   phase="upload";
   if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_WRITE,&up))goto done;
  }
  phase="submit";
  printf("FRAME=%u SIZE=%ux%u FLAGS=%u ALPHA=%u X0=%u\n",i,w,h,flags,alpha,x0);
  fflush(stdout);
  if(clock_gettime(CLOCK_MONOTONIC,&a))goto done;
  int ret=ioctl(fd,DRM_IOCTL_PD10_SGX_FRAME,&f);
  int err=ret?errno:0;
  if(clock_gettime(CLOCK_MONOTONIC,&b))goto done;
  printf("ERRNO=%d IRQ=%u BIF=%08x/%08x SUBMIT_US=%ld\n",err,f.irq,f.bif_status,f.bif_fault,
         (long)(b.tv_sec-a.tv_sec)*1000000+(b.tv_nsec-a.tv_nsec)/1000);
  fflush(stdout);
  if(ret||!f.irq||f.bif_fault||(f.bif_status&0x3fff))goto done;
  phase="read";
  if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_READ,&rd))goto done;
  unsigned bad=0,guard=0;
  for(unsigned p=0;p<w*h;p++){
   unsigned x=p%w,y=p/w,bg=src.handle?texel(x,y):f.background;
   unsigned fg=over_rgb(f.triangle.rgb,bg,alpha);
   int inside=x>=x0&&y>=y0;
   unsigned edge=x0+y0+side-1;
   int ok=matches(pixels[p],inside&&x+y<edge?fg:bg,alpha==128?1:0);
   if(inside&&x+y==edge)ok|=matches(pixels[p],fg,alpha==128?1:0);
   if(!ok){
    if(!bad)printf("FIRST_BAD=%u,%u GOT=%08x\n",x,y,pixels[p]);
    bad++;
   }
  }
  for(unsigned p=w*h;p<size/4;p++)guard+=pixels[p]!=0xa5a5a5a5U;
  printf("BAD_PIXELS=%u GUARD_CHANGED=%u\n",bad,guard);
  phase="clip";
  if(guard)goto done;
  phase="compare";
  if(!flags && i==1) {
   left_bad=bad;
   continue;
  }
  if(!flags && i==2)
   printf("FRAME_AB_128x64 LEFT_BAD=%u RIGHT_BAD=%u\n",left_bad,bad);
  if(bad||(!flags && i==2 && left_bad)){rc=2;goto done;}
 }
 if(!flags){
  phase="publish";
  if(publish_bg(dir,pixels))goto done;
 }
 puts("FRAME_RESULT=PASS");
 rc=0;
done:
 if(rc)printf("FRAME_RESULT=FAIL PHASE=%s\n",phase);
 if(src.handle)close_gem(fd,src.handle);
 while(allocated)close_gem(fd,dst[--allocated].handle);
 free(pixels);
 return rc;
}

/* CPU reference only. Keep the two guard words outside each visible frame. */
static int reference(void)
{
 const uint16_t tex[]={0xf800,0x07e0,0x001f,0xffff};
 const uint32_t bgra[]={0xffff0000,0xff00ff00,0xff0000ff,0xffffffff};
 const unsigned widths[]={64,128,256,512,1024};
 const unsigned n=1024*600;
 uint16_t *pool=calloc(2*(n+2),sizeof *pool);
 struct timespec start,end;
 if (!pool) return 1;
 int rc=1;
 for (unsigned i=0;i<4;i++) {
  if (ui565(bgra[i])!=tex[i] || ui_over(tex[i],0,255)!=tex[i] ||
      ui_over(tex[i],123,0)!=123) goto done;
 }
 if (ui_over(0xffff,0,128)!=0x8410) goto done;
 puts("CPU_ALPHA=PASS CPU_FORMATS=PASS");
 clock_gettime(CLOCK_MONOTONIC,&start);
 for (unsigned frame=0;frame<104;frame++) {
  unsigned w=widths[frame<4?frame:4],h=w==1024?600:w;
  uint16_t *p=pool+(frame%2)*(n+2)+1;
  p[-1]=p[w*h]=0xa55a;
  ui_scale(p,w,w,h,tex,2,2);
  if (p[-1]!=0xa55a || p[w*h]!=0xa55a) goto done;
  for (unsigned y=0;y<h;y++)
   for (unsigned x=0;x<w;x++)
    if (p[y*w+x]!=tex[(y>=h/2)*2+(x>=w/2)]) goto done;
 }
 clock_gettime(CLOCK_MONOTONIC,&end);
 printf("CPU_REFERENCE=PASS SIZE=1024x600 FRAMES=100 CPU_TOTAL_MS=%ld POOL_BYTES=%u\n",
        (long)(end.tv_sec-start.tv_sec)*1000+(end.tv_nsec-start.tv_nsec)/1000000,4*(n+2));
 rc=0;
done:
 free(pool);
 return rc;
}

#include "sgx-ta.h"

/* Upload relocated command data into a real BIF mapping. The slot sizes
 * describe this fixture only. Execution requires a bound TA context. */
static int prepare_ta(int fd, bool triangle)
{
 struct ta_program plan={4,0,4,512,4,0,48,TA_MTE_WORDS,32,16,48};
 const struct pd10_rect rects[]={{432,8,128,64,0xff00ff00},{8,8,56,48,0xff00ff00}};
 const struct pd10_rect single={8,8,48,48,0xff00ff00};
 struct drm_pd10_sgx_bo_create bo={.size=TA_BYTES};
 struct ta_packet a;
 uint32_t *mem=calloc(1,TA_BYTES),*copy=calloc(1,TA_POOL);
 int rc=1;
 if(!mem||!copy)goto done;
 if(fd<0)bo.gpu_va=0x40f000;
 else if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_CREATE,&bo)||bo.actual_size<TA_BYTES)goto done;
 plan.pds_base=bo.gpu_va&0x0ff00000U;
 if(!ta_pack(mem,TA_BYTES,bo.gpu_va,triangle?&single:rects,triangle?1:2,&plan,triangle,&a))goto done;
 if(triangle)ta_stage_bindings(mem,&a,&plan);
 if(fd>=0){
  struct pd10_sgx_upload up={PD10_SGX_ABI,bo.handle,0,TA_POOL,(uintptr_t)mem};
  struct drm_pd10_sgx_bo_read rd={.handle=bo.handle,.size=TA_POOL,.user_ptr=(uintptr_t)copy};
  if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_WRITE,&up)||ioctl(fd,DRM_IOCTL_PD10_SGX_BO_READ,&rd)||
     memcmp(mem,copy,TA_POOL)||!ta_links_ok(copy,a.first,a.pages))goto done;
 }
 if(triangle){
  struct ta_bindings b;
  const char *bad=ta_check64(fd<0?mem:copy,TA_POOL,bo.gpu_va,
                             fd<0?TA_BYTES:bo.actual_size,&b);
  if(bad){printf("TA_BINDINGS=FAIL FIELD=%s\n",bad);goto done;}
  printf("TA_BINDINGS=PASS SOURCE=%s TILES=4x4 VDM=%08x DPM=%08x PDS=%08x USE0=%08x USE10=%08x\n",
         fd<0?"HOST":"GEM",b.te[6],b.descriptor,b.pds,b.use0,b.use10);
 }
 printf("TA_INPUT=PACKED DPM_PAGES=%u FIRST=%u LAST=%u VDM_WORDS=%u VERTICES=%u INDICES=%u GEM_READBACK=%s\n",
        a.pages,a.first,a.first+a.pages-1,a.words,a.vertex_count,a.index_count,fd<0?"SKIP":"PASS");
 if(triangle){
  if(fd<0){
   printf("TA_FIXTURE=TRIANGLE SIZE=64x64 TA_SUBMIT=SKIP REASON=no-drm-fd\n");
  }else{
   struct drm_pd10_sgx_ta_submit ta;
   int ta_err;
   memset(&ta,0,sizeof ta);
   ta.ta_handle=bo.handle;
   ta.request_base=bo.gpu_va&0x0ff00000U;
   ta.pds_va=bo.gpu_va&0x0ff00000U;
   ta.use0_va=bo.gpu_va+TA_PIXEL_USE;
   ta.use10_va=bo.gpu_va+TA_USE;
   printf("TA_SUBMIT_RUN=STARTED BO=%08x/%u REQ=%08x PDS=%08x USE0=%08x USE10=%08x\n",
          (unsigned)bo.gpu_va,(unsigned)bo.actual_size,
          (unsigned)ta.request_base,(unsigned)ta.pds_va,
          (unsigned)ta.use0_va,(unsigned)ta.use10_va);
   fflush(stdout);
   (void)fsync(STDOUT_FILENO);
   ta_err=ioctl(fd,DRM_IOCTL_PD10_SGX_TA_SUBMIT,&ta)?errno:0;
   printf("TA_FIXTURE=TRIANGLE SIZE=64x64 TA_SUBMIT=%s ERRNO=%d TA_IRQ=%u EVENT=%08x BIF=%08x/%08x\n",
          ta_err?"FAIL":"PASS",ta_err,(unsigned)ta.irq_hits,
          (unsigned)ta.event_status,(unsigned)ta.bif_int_stat,
          (unsigned)ta.bif_fault);
   if(!ta_err){
    struct drm_pd10_sgx_bo_read rd={.handle=bo.handle,.size=TA_BYTES,.user_ptr=(uintptr_t)mem};
    if(!ioctl(fd,DRM_IOCTL_PD10_SGX_BO_READ,&rd)){
     unsigned nz=0;
     for(unsigned i=TA_POOL/4;i<TA_BYTES/4;i++)if(mem[i])nz++;
     printf("TA_OUT POOL_NONZERO=%u/%u\n",nz,(TA_BYTES-TA_POOL)/4U);
     printf("TA_OUT PSG=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x\n",
            mem[0x1d000/4+0],mem[0x1d000/4+1],mem[0x1d000/4+2],mem[0x1d000/4+3],
            mem[0x1d000/4+4],mem[0x1d000/4+5],mem[0x1d000/4+6],mem[0x1d000/4+7]);
     printf("TA_OUT PSG8=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x\n",
            mem[0x1d000/4+8],mem[0x1d000/4+9],mem[0x1d000/4+10],mem[0x1d000/4+11],
            mem[0x1d000/4+12],mem[0x1d000/4+13],mem[0x1d000/4+14],mem[0x1d000/4+15]);
     printf("TA_OUT PSG16=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x\n",
            mem[0x1d000/4+16],mem[0x1d000/4+17],mem[0x1d000/4+18],mem[0x1d000/4+19],
            mem[0x1d000/4+20],mem[0x1d000/4+21],mem[0x1d000/4+22],mem[0x1d000/4+23]);
     {
      unsigned snz=0,sfirst=0,sval=0;
      printf("TA_OUT NZ=");
      for(unsigned off=0x1b000U;off<TA_BYTES;off+=4U){
       uint32_t w=mem[off/4U];
       if(w){if(!snz){sfirst=off;sval=w;}if(snz<16U)printf("%s%06x=%08x",snz?" ":"",off,w);snz++;}
      }
      printf("%s\n",snz?"":"NONE");
      printf("TA_OUT SCAN=1b000..320000 NONZERO=%u FIRST=%08x/%08x\n",snz,sfirst,sval);
     }
     printf("TA_OUT DESC=");
     for(unsigned i=0;i<15U;i++)printf("%s%08x",i?"/":"",mem[TA_DESCRIPTOR/4U+i]);
     printf("\n");
     printf("TA_OUT TPC=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x\n",
            mem[0x1e000/4+0],mem[0x1e000/4+1],mem[0x1e000/4+2],mem[0x1e000/4+3],
            mem[0x1e000/4+4],mem[0x1e000/4+5],mem[0x1e000/4+6],mem[0x1e000/4+7]);
     printf("TA_OUT STATE=%08x/%08x/%08x/%08x CTRL=%08x/%08x/%08x/%08x\n",
            mem[0x1b000/4+0],mem[0x1b000/4+1],mem[0x1b000/4+2],mem[0x1b000/4+3],
            mem[0x1c000/4+0],mem[0x1c000/4+1],mem[0x1c000/4+2],mem[0x1c000/4+3]);
     {
      struct drm_pd10_sgx_bo_create out3d={.size=64U*64U*4U};
      if(!ioctl(fd,DRM_IOCTL_PD10_SGX_BO_CREATE,&out3d)){
       struct drm_pd10_sgx_render3d r3d={.out_handle=out3d.handle,.scene=PD10_SGX_RENDER3D_RED};
       uint32_t *px=calloc(64U*64U,4U);
       int e3d;
       r3d.reserved[0]=bo.handle;
       e3d=ioctl(fd,DRM_IOCTL_PD10_SGX_RENDER3D,&r3d)?errno:0;
       if(!e3d&&px){
        struct drm_pd10_sgx_bo_read rd3={.handle=out3d.handle,.size=64U*64U*4U,.user_ptr=(uintptr_t)px};
        unsigned nz=0,bad=4096U;
        if(!ioctl(fd,DRM_IOCTL_PD10_SGX_BO_READ,&rd3)){
         for(unsigned i=0;i<64U*64U;i++)if(px[i])nz++;
         bad=stage6_bad_pixels(px,PD10_SGX_RENDER3D_GREEN);
        }
        printf("TA_3D_64x64 ERR=%d IRQ=%u EVT=%08x BIF=%08x/%08x NZ=%u/4096 BAD_PIXELS=%u PX0=%08x BG0=%08x\n",
               e3d,(unsigned)r3d.irq_hits,(unsigned)r3d.event_status,
               (unsigned)r3d.bif_int_stat,(unsigned)r3d.bif_fault,nz,bad,px[8U*64U+8U],px[0]);
       }else{
        printf("TA_3D_64x64 ERR=%d IRQ=%u EVT=%08x BIF=%08x/%08x\n",
               e3d,(unsigned)r3d.irq_hits,(unsigned)r3d.event_status,
               (unsigned)r3d.bif_int_stat,(unsigned)r3d.bif_fault);
       }
       free(px);
      }
     }
    }
   }
   fflush(stdout);
   (void)fsync(STDOUT_FILENO);
  }
 }
 printf("VERTEX_PDS=LINKED USSE=XYZW MTE_STATE=PACKED MTE_WORDS=11 TA_KICK=NOT_SUBMITTED\n");
 rc=0;
done:
 if(bo.handle)close_gem(fd,bo.handle);
 free(copy);
 free(mem);
 return rc;
}

static int faza2_bad_pixels(const uint32_t *pixels, uint32_t bg, uint32_t fg)
{
	const unsigned side = PD10_SGX_RENDER3D_SIDE;
	unsigned x, y, bad = 0;

	bg &= 0xffffffU;
	fg &= 0xffffffU;
	for (y = 0; y < side; y++) {
		for (x = 0; x < side; x++) {
			uint32_t pixel = pixels[y * side + x] & 0xffffffU;

			if (x >= 8U && y >= 8U) {
				if (x + y == 63U) {
					bad += pixel != fg && pixel != bg;
					continue;
				}
				if (x + y < 63U) {
					bad += pixel != fg;
					continue;
				}
			}
			bad += pixel != bg;
		}
	}
	return (int)bad;
}

static void faza2_pack_limm_end(uint32_t *dst, uint32_t rgba)
{
	dst[0] = rgba & 0x001fffffU;
	dst[1] = 0xfca40001U | (((rgba >> 26) & 0x3fU) << 12) | (((rgba >> 21) & 0x1fU) << 4);
}

static int faza2_run_shader(int fd, uint32_t ctx_id, uint32_t handle,
			    uint32_t bg, uint32_t fg_rgba, const char *label,
			    uint32_t *pixels, uint32_t *out_fence)
{
	struct drm_pd10_sgx_shader_exec ex;
	struct drm_pd10_sgx_bo_read rd;
	int err, bad;

	memset(&ex, 0, sizeof ex);
	ex.version = PD10_SGX_ABI;
	ex.ctx_id = ctx_id;
	ex.out_handle = handle;
	ex.background = bg & 0xffffffU;
	ex.shader_dwords = 2U;
	faza2_pack_limm_end(ex.shader, fg_rgba);
	err = ioctl(fd, DRM_IOCTL_PD10_SGX_SHADER_EXEC, &ex) ? errno : 0;
	if (err) {
		printf("FAZA2_SHADER_%s=FAIL ERRNO=%d IRQ=%u EVT=%08x BIF=%08x/%08x US=%u\n",
		       label, err, ex.irq_hits, ex.event_status,
		       ex.bif_int_stat, ex.bif_fault, ex.elapsed_us);
		return 1;
	}
	memset(&rd, 0, sizeof rd);
	rd.handle = handle;
	rd.size = PD10_SGX_RENDER3D_BYTES;
	rd.user_ptr = (uint64_t)(uintptr_t)pixels;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd) != 0) {
		printf("FAZA2_SHADER_%s=FAIL STAGE=bo_read ERRNO=%d\n", label, errno);
		return 1;
	}
	bad = faza2_bad_pixels(pixels, bg, fg_rgba);
	if (out_fence)
		*out_fence = ex.fence;
	printf("FAZA2_SHADER_%s=%s FENCE=%u IRQ=%u BIF=%08x/%08x US=%u BAD_PIXELS=%d\n",
	       label, bad == 0 && ex.irq_hits ? "PASS" : "FAIL",
	       ex.fence, ex.irq_hits, ex.bif_int_stat, ex.bif_fault, ex.elapsed_us, bad);
	return bad != 0 || !ex.irq_hits;
}

static int faza2_test(int fd)
{
	static uint32_t pixels[PD10_SGX_RENDER3D_BYTES / sizeof(uint32_t)];
	struct pd10_sgx_caps caps = {.version = PD10_SGX_ABI};
	struct drm_pd10_sgx_bo_create bo = {.size = sizeof(pixels)};
	struct drm_pd10_sgx_ctx ctx = {.version = PD10_SGX_ABI};
	struct drm_pd10_sgx_wait_fence wf;
	struct drm_pd10_sgx_shader_exec bad_ex;
	struct drm_pd10_sgx_recover rec;
	uint32_t f1 = 0, f2 = 0, f3 = 0;
	int failed = 0, err;

	if (ioctl(fd, DRM_IOCTL_PD10_SGX_GET_CAPS, &caps) != 0) {
		printf("FAZA2_CAPS=FAIL ERRNO=%d\nFAZA2_RESULT=FAIL\n", errno);
		return 1;
	}
	printf("FAZA2_CAPS=PASS FLAGS=%08x CTX=%u RECOVER=%u SHADER=%u\n",
	       caps.flags, !!(caps.flags & PD10_CAP_CTX_QUEUE),
	       !!(caps.flags & PD10_CAP_RECOVERY),
	       !!(caps.flags & PD10_CAP_SHADER_SUBMIT));
	if ((caps.flags & (PD10_CAP_CTX_QUEUE | PD10_CAP_RECOVERY | PD10_CAP_SHADER_SUBMIT)) !=
	    (PD10_CAP_CTX_QUEUE | PD10_CAP_RECOVERY | PD10_CAP_SHADER_SUBMIT)) {
		puts("FAZA2_RESULT=FAIL REASON=missing-caps");
		return 1;
	}

	if (ioctl(fd, DRM_IOCTL_PD10_SGX_CTX_CREATE, &ctx) != 0 || !ctx.ctx_id) {
		printf("FAZA2_CTX=FAIL ERRNO=%d\nFAZA2_RESULT=FAIL\n", errno);
		return 1;
	}
	printf("FAZA2_CTX_CREATE=PASS CTX_ID=%u RESET_EPOCH=%u\n", ctx.ctx_id, ctx.reset_count);

	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0) {
		printf("FAZA2_BO=FAIL ERRNO=%d\n", errno);
		failed = 1;
		goto out_ctx;
	}

	failed |= faza2_run_shader(fd, ctx.ctx_id, bo.handle, 0x000040U, 0xff00ffffU, "CYAN", pixels, &f1);
	failed |= faza2_run_shader(fd, ctx.ctx_id, bo.handle, 0x002000U, 0xffff00ffU, "MAGENTA", pixels, &f2);

	memset(&wf, 0, sizeof wf);
	wf.version = PD10_SGX_ABI;
	wf.ctx_id = ctx.ctx_id;
	wf.fence = f2;
	wf.timeout_ms = 500U;
	err = ioctl(fd, DRM_IOCTL_PD10_SGX_WAIT_FENCE, &wf) ? errno : 0;
	printf("FAZA2_WAIT_FENCE=%s ERRNO=%d TARGET=%u COMPLETED=%u EPOCH=%u BIF=%08x/%08x\n",
	       err == 0 && f1 == 1U && f2 == 2U && wf.completed_fence >= f2 ? "PASS" : "FAIL",
	       err, f2, wf.completed_fence, wf.reset_count, wf.bif_int_stat, wf.bif_fault);
	if (err || f1 != 1U || f2 != 2U || wf.completed_fence < f2)
		failed = 1;

	/* Negative safety test: ST opcode (0xf02a0000) must be rejected with EINVAL. */
	memset(&bad_ex, 0, sizeof bad_ex);
	bad_ex.version = PD10_SGX_ABI;
	bad_ex.ctx_id = ctx.ctx_id;
	bad_ex.out_handle = bo.handle;
	bad_ex.shader_dwords = 2U;
	bad_ex.shader[0] = 0x80004002U;
	bad_ex.shader[1] = 0xf02a0000U;
	err = ioctl(fd, DRM_IOCTL_PD10_SGX_SHADER_EXEC, &bad_ex) ? errno : 0;
	printf("FAZA2_SAFETY_REJECT_ST=%s ERRNO=%d\n", err == EINVAL ? "PASS" : "FAIL", err);
	if (err != EINVAL)
		failed = 1;

	/* Hardware recovery test + post-recovery shader execution proof. */
	memset(&rec, 0, sizeof rec);
	rec.version = PD10_SGX_ABI;
	err = ioctl(fd, DRM_IOCTL_PD10_SGX_RECOVER, &rec) ? errno : 0;
	printf("FAZA2_RECOVER=%s ERRNO=%d EPOCH=%u PRE_BIF=%08x/%08x POST_ID=%08x/%08x POST_BIF=%08x/%08x CLK=%08x\n",
	       err == 0 && rec.post_core_id == 0x01160000U && rec.post_bif_fault == 0U ? "PASS" : "FAIL",
	       err, rec.reset_count, rec.pre_bif_stat, rec.pre_bif_fault,
	       rec.post_core_id, rec.post_core_rev, rec.post_bif_stat,
	       rec.post_bif_fault, rec.post_clkstat);
	if (err || rec.post_core_id != 0x01160000U || rec.post_bif_fault != 0U)
		failed = 1;
	else
		failed |= faza2_run_shader(fd, ctx.ctx_id, bo.handle, 0x101010U, 0xffffff00U, "POST_RECOVER_YELLOW", pixels, &f3);

	(void)close_gem(fd, bo.handle);
out_ctx:
	err = ioctl(fd, DRM_IOCTL_PD10_SGX_CTX_DESTROY, &ctx) ? errno : 0;
	printf("FAZA2_CTX_DESTROY=%s ERRNO=%d\n", err == 0 ? "PASS" : "FAIL", err);
	if (err)
		failed = 1;
	printf("FAZA2_RESULT=%s\n", failed ? "FAIL" : "PASS");
	return failed ? 1 : 0;
}

static int faza3_test(int fd)
{
	static uint32_t pixels[PD10_SGX_RENDER3D_BYTES / sizeof(uint32_t)];
	struct drm_pd10_sgx_bo_create bo = {.size = sizeof(pixels)};
	struct drm_pd10_sgx_ctx ctx = {.version = PD10_SGX_ABI};
	struct drm_pd10_sgx_wait_fence wf;
	unsigned i, passed = 0;
	int failed = 0, err;

	if (ioctl(fd, DRM_IOCTL_PD10_SGX_CTX_CREATE, &ctx) != 0 || !ctx.ctx_id) {
		printf("FAZA3_CTX=FAIL ERRNO=%d\nFAZA3_RESULT=FAIL\n", errno);
		return 1;
	}
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0) {
		printf("FAZA3_BO=FAIL ERRNO=%d\n", errno);
		failed = 1;
		goto out_ctx;
	}

	for (i = 0; i < PD10_FAZA3_SHADER_COUNT; i++) {
		const struct pd10_faza3_shader *sh = &pd10_faza3_shaders[i];
		struct drm_pd10_sgx_shader_exec ex;
		struct drm_pd10_sgx_bo_read rd;
		uint32_t sample_fg, sample_bg;
		int bad, ok;

		memset(&ex, 0, sizeof ex);
		ex.version = PD10_SGX_ABI;
		ex.ctx_id = ctx.ctx_id;
		ex.out_handle = bo.handle;
		ex.background = sh->background;
		ex.temps = sh->temps;
		ex.shader_dwords = sh->dwords;
		memcpy(ex.shader, sh->words, sh->dwords * sizeof(uint32_t));

		err = ioctl(fd, DRM_IOCTL_PD10_SGX_SHADER_EXEC, &ex) ? errno : 0;
		if (err) {
			printf("FAZA3_%s=FAIL ERRNO=%d IRQ=%u EVT=%08x BIF=%08x/%08x US=%u\n",
			       sh->name, err, ex.irq_hits, ex.event_status,
			       ex.bif_int_stat, ex.bif_fault, ex.elapsed_us);
			failed = 1;
			continue;
		}
		memset(&rd, 0, sizeof rd);
		rd.handle = bo.handle;
		rd.size = PD10_SGX_RENDER3D_BYTES;
		rd.user_ptr = (uint64_t)(uintptr_t)pixels;
		if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd) != 0) {
			printf("FAZA3_%s=FAIL STAGE=bo_read ERRNO=%d\n", sh->name, errno);
			failed = 1;
			continue;
		}
		sample_bg = pixels[0];
		sample_fg = pixels[16U * PD10_SGX_RENDER3D_SIDE + 16U];
		bad = faza2_bad_pixels(pixels, sh->background, sh->expected_rgb);
		if (sh->exact_pixels)
			ok = (bad == 0 && ex.irq_hits > 0U && ex.bif_fault == 0U);
		else
			ok = (ex.irq_hits > 0U && ex.bif_fault == 0U &&
			      (sample_bg & 0xffffffU) == sh->background &&
			      (sample_fg & 0xffffffU) != sh->background);
		if (ok)
			passed++;
		else
			failed = 1;
		printf("FAZA3_%s=%s FENCE=%u IRQ=%u BIF=%08x/%08x US=%u BAD=%d FG=%08x BG=%08x WANT=%06x\n",
		       sh->name, ok ? "PASS" : "FAIL", ex.fence, ex.irq_hits,
		       ex.bif_int_stat, ex.bif_fault, ex.elapsed_us,
		       bad, sample_fg, sample_bg, sh->expected_rgb);
	}

	memset(&wf, 0, sizeof wf);
	wf.version = PD10_SGX_ABI;
	wf.ctx_id = ctx.ctx_id;
	wf.fence = PD10_FAZA3_SHADER_COUNT;
	wf.timeout_ms = 500U;
	err = ioctl(fd, DRM_IOCTL_PD10_SGX_WAIT_FENCE, &wf) ? errno : 0;
	printf("FAZA3_FENCE=%s ERRNO=%d COMPLETED=%u/%u\n",
	       err == 0 && wf.completed_fence >= PD10_FAZA3_SHADER_COUNT ? "PASS" : "FAIL",
	       err, wf.completed_fence, PD10_FAZA3_SHADER_COUNT);
	if (err || wf.completed_fence < PD10_FAZA3_SHADER_COUNT)
		failed = 1;

	(void)close_gem(fd, bo.handle);
out_ctx:
	(void)ioctl(fd, DRM_IOCTL_PD10_SGX_CTX_DESTROY, &ctx);
	printf("FAZA3_SUMMARY=%u/%u\nFAZA3_RESULT=%s\n",
	       passed, PD10_FAZA3_SHADER_COUNT, failed ? "FAIL" : "PASS");
	return failed ? 1 : 0;
}

static int faza4_egl_gles2_test(void)
{
	enum { SIDE = 64, FRAMES = 8 };
	const EGLint cfg_attrs[] = {
		EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
		EGL_NONE,
	};
	const EGLint surf_attrs[] = {EGL_WIDTH, SIDE, EGL_HEIGHT, SIDE, EGL_NONE};
	const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
	EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	EGLSurface surf = EGL_NO_SURFACE;
	EGLContext ctx = EGL_NO_CONTEXT;
	EGLConfig cfg;
	EGLint ncfg = 0, maj = 0, min = 0;
	GLuint vs = 0, fs = 0, prog = 0, vbo = 0, fbo = 0, fbo_tex = 0;
	GLint ok = 0, pos_loc = -1, col_loc = -1;
	const char *renderer = NULL;
	GLubyte pixels[SIDE][SIDE][4];
	int frame, failed = 0, fbo_ok = 0, vbo_ok = 0;

	if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &maj, &min) ||
	    !eglBindAPI(EGL_OPENGL_ES_API) ||
	    !eglChooseConfig(dpy, cfg_attrs, &cfg, 1, &ncfg) || !ncfg) {
		printf("FAZA4_EGL_INIT=FAIL ERR=0x%x\nFAZA4_RESULT=FAIL\n", (unsigned)eglGetError());
		return 1;
	}
	surf = eglCreatePbufferSurface(dpy, cfg, surf_attrs);
	ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attrs);
	if (surf == EGL_NO_SURFACE || ctx == EGL_NO_CONTEXT ||
	    !eglMakeCurrent(dpy, surf, surf, ctx)) {
		printf("FAZA4_EGL_CTX=FAIL ERR=0x%x\n", (unsigned)eglGetError());
		failed = 1;
		goto out;
	}
	renderer = (const char *)glGetString(GL_RENDERER);
	printf("FAZA4_EGL_INIT=PASS VER=%d.%d RENDERER=%s\n",
	       (int)maj, (int)min, renderer ? renderer : "(null)");
	if (!renderer || !strstr(renderer, "SGX531")) {
		failed = 1;
		goto out;
	}

	{
		const char *vs_src = "attribute vec2 pos; void main(){ gl_Position=vec4(pos,0.0,1.0); }";
		const char *fs_src = "precision mediump float; uniform vec4 rgba; void main(){ gl_FragColor=rgba; }";

		vs = glCreateShader(GL_VERTEX_SHADER);
		glShaderSource(vs, 1, &vs_src, NULL);
		glCompileShader(vs);
		glGetShaderiv(vs, GL_COMPILE_STATUS, &ok);
		fs = glCreateShader(GL_FRAGMENT_SHADER);
		glShaderSource(fs, 1, &fs_src, NULL);
		glCompileShader(fs);
		glGetShaderiv(fs, GL_COMPILE_STATUS, &ok);
		prog = glCreateProgram();
		glAttachShader(prog, vs);
		glAttachShader(prog, fs);
		glLinkProgram(prog);
		glGetProgramiv(prog, GL_LINK_STATUS, &ok);
		if (!ok) {
			puts("FAZA4_PROGRAM=FAIL");
			failed = 1;
			goto out;
		}
		glUseProgram(prog);
		pos_loc = glGetAttribLocation(prog, "pos");
		col_loc = glGetUniformLocation(prog, "rgba");
		if (pos_loc < 0 || col_loc < 0) {
			puts("FAZA4_LOCS=FAIL");
			failed = 1;
			goto out;
		}
	}

	glViewport(0, 0, SIDE, SIDE);
	glDisable(GL_DITHER);
	glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
	glEnableVertexAttribArray((GLuint)pos_loc);

	/* 1) VBO-backed 8 frames alternating red/green triangles + glReadPixels verify. */
	glGenBuffers(1, &vbo);
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	vbo_ok = 1;
	for (frame = 0; frame < FRAMES; frame++) {
		const int green = frame % 2, left = green ? 16 : 8;
		const int bottom = 8, extent = 40;
		const float x = 2.0f * left / SIDE - 1.0f;
		const float y = 2.0f * bottom / SIDE - 1.0f;
		const float span = 2.0f * extent / SIDE;
		const GLfloat verts[6] = { x, y, x + span, y, x, y + span };
		unsigned bad = 0;
		int px, py;
		GLenum glerr;

		glClear(GL_COLOR_BUFFER_BIT);
		glUniform4f(col_loc, green ? 0.0f : 1.0f, green ? 1.0f : 0.0f, 0.0f, 1.0f);
		glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof verts, verts, GL_DYNAMIC_DRAW);
		glVertexAttribPointer((GLuint)pos_loc, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		memset(pixels, 0, sizeof pixels);
		glReadPixels(0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
		glerr = glGetError();
		for (py = 0; py < SIDE; py++) {
			for (px = 0; px < SIDE; px++) {
				const int lx = px - left, ly = py - bottom;
				const GLubyte blue[4] = {0, 0, 255, 255};
				const GLubyte solid[4] = {green ? 0 : 255, green ? 255 : 0, 0, 255};
				const int inside = lx >= 0 && ly >= 0;

				if (inside && lx + ly == extent - 1)
					continue;
				bad += memcmp(pixels[py][px],
					      inside && lx + ly < extent - 1 ? solid : blue,
					      4) != 0;
			}
		}
		if (bad || glerr != GL_NO_ERROR) {
			printf("FAZA4_VBO_FRAME=%d FAIL BAD=%u GLERR=0x%x\n",
			       frame, bad, (unsigned)glerr);
			vbo_ok = 0;
			failed = 1;
			break;
		}
	}
	printf("FAZA4_GLES2_VBO=%s FRAMES=%d\n", vbo_ok ? "PASS" : "FAIL", FRAMES);

	/* 2) FBO offscreen render-to-texture + glReadPixels verify. */
	glGenTextures(1, &fbo_tex);
	glBindTexture(GL_TEXTURE_2D, fbo_tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, SIDE, SIDE, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_tex, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
		const GLfloat verts[6] = { -0.75f, -0.75f, 0.50f, -0.75f, -0.75f, 0.50f };
		GLenum glerr;

		glBindTexture(GL_TEXTURE_2D, 0);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glUniform4f(col_loc, 1.0f, 1.0f, 0.0f, 1.0f);
		glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof verts, verts, GL_STATIC_DRAW);
		glVertexAttribPointer((GLuint)pos_loc, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		memset(pixels, 0, sizeof pixels);
		glReadPixels(0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
		glerr = glGetError();
		fbo_ok = (glerr == GL_NO_ERROR &&
			  pixels[16][16][0] == 255 && pixels[16][16][1] == 255 && pixels[16][16][2] == 0 &&
			  pixels[0][0][0] == 0 && pixels[0][0][1] == 0 && pixels[0][0][2] == 0);
		printf("FAZA4_GLES2_FBO=%s GLERR=0x%x FG=%02x%02x%02x BG=%02x%02x%02x\n",
		       fbo_ok ? "PASS" : "FAIL", (unsigned)glerr,
		       pixels[16][16][0], pixels[16][16][1], pixels[16][16][2],
		       pixels[0][0][0], pixels[0][0][1], pixels[0][0][2]);
	} else {
		puts("FAZA4_GLES2_FBO=FAIL STATUS=incomplete");
	}
	if (!fbo_ok)
		failed = 1;
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glDeleteFramebuffers(1, &fbo);
	glDeleteTextures(1, &fbo_tex);
	glDeleteBuffers(1, &vbo);

out:
	if (prog)
		glDeleteProgram(prog);
	if (vs)
		glDeleteShader(vs);
	if (fs)
		glDeleteShader(fs);
	if (dpy != EGL_NO_DISPLAY) {
		eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		if (surf != EGL_NO_SURFACE)
			eglDestroySurface(dpy, surf);
		if (ctx != EGL_NO_CONTEXT)
			eglDestroyContext(dpy, ctx);
		eglTerminate(dpy);
	}
	printf("FAZA4_RESULT=%s\n", failed ? "FAIL" : "PASS");
	return failed ? 1 : 0;
}

static int ta_3d_handoff_test(int fd)
{
	static uint32_t pixels[PD10_SGX_RENDER3D_BYTES / sizeof(uint32_t)];
	static uint32_t rgn[48], tpc[16];
	struct ta_program plan = {4, 0, 4, 512, 4, 0, 48, TA_MTE_WORDS, 32, 16, 48};
	const struct pd10_rect single = {8, 8, 48, 48, 0xff00ff00U};
	struct drm_pd10_sgx_bo_create ta_bo = {.size = TA_BYTES};
	struct drm_pd10_sgx_bo_create out_bo = {.size = sizeof(pixels)};
	struct drm_pd10_sgx_ta_submit ta;
	struct drm_pd10_sgx_render3d r3d;
	struct drm_pd10_sgx_bo_read rd;
	struct pd10_sgx_upload up;
	struct ta_packet a;
	uint32_t *mem = calloc(1, TA_BYTES);
	unsigned i, rgn_nz = 0, nonzero = 0, green = 0, blue = 0, other = 0, bad = 0;
	int err, rc = 1;

	if (!mem) {
		puts("TA3D_RESULT=FAIL REASON=oom");
		return 1;
	}
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &ta_bo) != 0 || ta_bo.actual_size < TA_BYTES) {
		printf("TA3D_TA_BO=FAIL ERRNO=%d\nTA3D_RESULT=FAIL\n", errno);
		goto done;
	}
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &out_bo) != 0) {
		printf("TA3D_OUT_BO=FAIL ERRNO=%d\nTA3D_RESULT=FAIL\n", errno);
		goto done;
	}
	plan.pds_base = ta_bo.gpu_va & 0x0ff00000U;
	if (!ta_pack(mem, TA_BYTES, ta_bo.gpu_va, &single, 1, &plan, true, &a)) {
		puts("TA3D_PACK=FAIL\nTA3D_RESULT=FAIL");
		goto done;
	}
	ta_stage_bindings(mem, &a, &plan);
	memset(&up, 0, sizeof up);
	up.version = PD10_SGX_ABI;
	up.handle = ta_bo.handle;
	up.size = TA_POOL;
	up.user_ptr = (uint64_t)(uintptr_t)mem;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_WRITE, &up) != 0) {
		printf("TA3D_UPLOAD=FAIL ERRNO=%d\nTA3D_RESULT=FAIL\n", errno);
		goto done;
	}

	memset(&ta, 0, sizeof ta);
	ta.ta_handle = ta_bo.handle;
	ta.request_base = ta_bo.gpu_va & 0x0ff00000U;
	ta.pds_va = ta_bo.gpu_va & 0x0ff00000U;
	ta.use0_va = ta_bo.gpu_va + TA_PIXEL_USE;
	ta.use10_va = ta_bo.gpu_va + TA_USE;
	err = ioctl(fd, DRM_IOCTL_PD10_SGX_TA_SUBMIT, &ta) ? errno : 0;
	printf("TA3D_TA=%s ERRNO=%d IRQ=%u EVENT=%08x BIF=%08x/%08x BO=%08x\n",
	       err ? "FAIL" : "PASS", err, ta.irq_hits, ta.event_status,
	       ta.bif_int_stat, ta.bif_fault, ta_bo.gpu_va);
	if (err) {
		puts("TA3D_RESULT=FAIL STAGE=ta");
		goto done;
	}

	/* Read back hardware-generated TE region headers (0x1d000) and TPC (0x1e000). */
	memset(rgn, 0, sizeof rgn);
	memset(tpc, 0, sizeof tpc);
	memset(&rd, 0, sizeof rd);
	rd.handle = ta_bo.handle;
	rd.offset = 0x1d000U;
	rd.size = sizeof rgn;
	rd.user_ptr = (uint64_t)(uintptr_t)rgn;
	(void)ioctl(fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd);
	rd.offset = 0x1e000U;
	rd.size = sizeof tpc;
	rd.user_ptr = (uint64_t)(uintptr_t)tpc;
	(void)ioctl(fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd);
	for (i = 0; i < 16U; i++)
		rgn_nz += (rgn[3 * i] || rgn[3 * i + 1] || rgn[3 * i + 2]);
	printf("TA3D_TE_RGN NONZERO=%u/16 R0=%08x/%08x/%08x R1=%08x/%08x/%08x R15=%08x/%08x/%08x TPC=%08x/%08x/%08x/%08x\n",
	       rgn_nz,
	       rgn[0], rgn[1], rgn[2],
	       rgn[3], rgn[4], rgn[5],
	       rgn[45], rgn[46], rgn[47],
	       tpc[0], tpc[1], tpc[2], tpc[3]);

	/* Kick hardware 3D consuming TA_BO's TE_PSGREGION_BASE (reserved[0]=ta_bo.handle). */
	memset(&r3d, 0, sizeof r3d);
	r3d.out_handle = out_bo.handle;
	r3d.scene = PD10_SGX_RENDER3D_RED;
	r3d.reserved[0] = ta_bo.handle;
	err = ioctl(fd, DRM_IOCTL_PD10_SGX_RENDER3D, &r3d) ? errno : 0;
	printf("TA3D_3D=%s ERRNO=%d IRQ=%u EVENT=%08x BIF=%08x/%08x\n",
	       err ? "FAIL" : "PASS", err, r3d.irq_hits, r3d.event_status,
	       r3d.bif_int_stat, r3d.bif_fault);

	memset(pixels, 0, sizeof pixels);
	memset(&rd, 0, sizeof rd);
	rd.handle = out_bo.handle;
	rd.size = sizeof pixels;
	rd.user_ptr = (uint64_t)(uintptr_t)pixels;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd) != 0) {
		printf("TA3D_READBACK=FAIL ERRNO=%d\nTA3D_RESULT=FAIL\n", errno);
		goto done;
	}
	for (i = 0; i < PD10_SGX_RENDER3D_SIDE * PD10_SGX_RENDER3D_SIDE; i++) {
		uint32_t rgb = pixels[i] & 0xffffffU;

		nonzero += pixels[i] != 0U;
		if (rgb == 0x00ff00U)
			green++;
		else if (rgb == 0x0000ffU)
			blue++;
		else
			other++;
	}
	bad = (unsigned)faza2_bad_pixels(pixels, 0x0000ffU, 0x00ff00U);
	printf("TA3D_PIXELS NONZERO=%u/4096 GREEN=%u BLUE=%u OTHER=%u BAD=%u P00=%08x P1616=%08x P3232=%08x\n",
	       nonzero, green, blue, other, bad,
	       pixels[0], pixels[16U * 64U + 16U], pixels[32U * 64U + 32U]);
	if (!err && r3d.irq_hits && !r3d.bif_fault && !bad) {
		puts("TA3D_RESULT=PASS");
		rc = 0;
	} else {
		puts("TA3D_RESULT=FAIL");
	}
done:
	if (out_bo.handle)
		close_gem(fd, out_bo.handle);
	if (ta_bo.handle)
		close_gem(fd, ta_bo.handle);
	free(mem);
	return rc;
}

static int faza5_ta_gles2_test(void)
{
	static const char *vs_src =
		"attribute vec2 pos;\n"
		"void main(){ gl_Position = vec4(pos, 0.0, 1.0); }\n";
	static const char *fs_src =
		"uniform vec4 rgba;\n"
		"void main(){ gl_FragColor = rgba; }\n";
	static const GLfloat quad_v[] = {
		-0.5f, -0.5f,
		 0.5f, -0.5f,
		 0.5f,  0.5f,
		-0.5f,  0.5f
	};
	static const GLushort quad_i[] = { 0, 1, 2, 0, 2, 3 };
	static const GLfloat fan_v[] = {
		 0.0f,   0.0f,
		 0.0f,  -0.75f,
		 0.75f,  0.0f,
		 0.0f,   0.75f,
		-0.75f,  0.0f,
		 0.0f,  -0.75f
	};
	static const EGLint cfg_attr[] = {
		EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
		EGL_NONE
	};
	static const EGLint pbuf_attr[] = { EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE };
	static const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLDisplay dpy;
	EGLConfig cfg = NULL;
	EGLint ncfg = 0, maj = 0, min = 0;
	EGLSurface surf = EGL_NO_SURFACE;
	EGLContext ctx = EGL_NO_CONTEXT;
	GLuint vs = 0, fs = 0, prog = 0, vbo = 0, ibo = 0;
	GLint a_pos, u_rgba;
	uint8_t px[64U * 64U * 4U];
	unsigned i, cyan_px = 0, yellow_px = 0;
	uint32_t q1, q2, qbg, fc, f1, f2, f3, f4, fbg;
	int quad_ok = 0, fan_ok = 0;
	GLenum err1, err2;

	dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	if (!eglInitialize(dpy, &maj, &min) ||
	    !eglBindAPI(EGL_OPENGL_ES_API) ||
	    !eglChooseConfig(dpy, cfg_attr, &cfg, 1, &ncfg) || ncfg < 1) {
		printf("FAZA5_EGL=FAIL ERR=0x%x\nFAZA5_RESULT=FAIL\n", (unsigned)eglGetError());
		return 1;
	}
	surf = eglCreatePbufferSurface(dpy, cfg, pbuf_attr);
	ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
	if (surf == EGL_NO_SURFACE || ctx == EGL_NO_CONTEXT ||
	    !eglMakeCurrent(dpy, surf, surf, ctx)) {
		printf("FAZA5_CTX=FAIL ERR=0x%x\nFAZA5_RESULT=FAIL\n", (unsigned)eglGetError());
		eglTerminate(dpy);
		return 1;
	}
	vs = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(vs, 1, &vs_src, NULL);
	glCompileShader(vs);
	fs = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(fs, 1, &fs_src, NULL);
	glCompileShader(fs);
	prog = glCreateProgram();
	glAttachShader(prog, vs);
	glAttachShader(prog, fs);
	glLinkProgram(prog);
	glUseProgram(prog);
	a_pos = glGetAttribLocation(prog, "pos");
	u_rgba = glGetUniformLocation(prog, "rgba");
	glViewport(0, 0, 64, 64);
	glGenBuffers(1, &vbo);
	glGenBuffers(1, &ibo);

	/* 1. Multi-triangle quad via VBO + IBO (glDrawElements -> hardware TA -> 3D) */
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(quad_v), quad_v, GL_STATIC_DRAW);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)sizeof(quad_i), quad_i, GL_STATIC_DRAW);
	glEnableVertexAttribArray((GLuint)a_pos);
	glVertexAttribPointer((GLuint)a_pos, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
	glUniform4f(u_rgba, 0.0f, 1.0f, 1.0f, 1.0f);
	glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (const void *)0);
	err1 = glGetError();
	memset(px, 0, sizeof px);
	glReadPixels(0, 0, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, px);
	for (i = 0; i < 64U * 64U; i++) {
		uint32_t rgb = ((uint32_t)px[4U * i] << 16) |
			       ((uint32_t)px[4U * i + 1U] << 8) |
			       (uint32_t)px[4U * i + 2U];
		if (rgb == 0x00ffffU)
			cyan_px++;
	}
	q1 = ((uint32_t)px[(20U * 64U + 36U) * 4U] << 16) |
	     ((uint32_t)px[(20U * 64U + 36U) * 4U + 1U] << 8) |
	     (uint32_t)px[(20U * 64U + 36U) * 4U + 2U];
	q2 = ((uint32_t)px[(40U * 64U + 24U) * 4U] << 16) |
	     ((uint32_t)px[(40U * 64U + 24U) * 4U + 1U] << 8) |
	     (uint32_t)px[(40U * 64U + 24U) * 4U + 2U];
	qbg = ((uint32_t)px[(4U * 64U + 4U) * 4U] << 16) |
	      ((uint32_t)px[(4U * 64U + 4U) * 4U + 1U] << 8) |
	      (uint32_t)px[(4U * 64U + 4U) * 4U + 2U];
	quad_ok = (err1 == GL_NO_ERROR && q1 == 0x00ffffU && q2 == 0x00ffffU &&
		   qbg != 0x00ffffU && cyan_px >= 800U);
	printf("FAZA5_IBO_QUAD=%s GLERR=0x%x CYAN_PX=%u T1=%06x T2=%06x BG=%06x\n",
	       quad_ok ? "PASS" : "FAIL", (unsigned)err1, cyan_px, q1, q2, qbg);

	/* 2. 4-triangle diamond mesh via GL_TRIANGLE_FAN (glDrawArrays -> hardware TA -> 3D) */
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(fan_v), fan_v, GL_STATIC_DRAW);
	glVertexAttribPointer((GLuint)a_pos, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
	glUniform4f(u_rgba, 1.0f, 1.0f, 0.0f, 1.0f);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 6);
	err2 = glGetError();
	memset(px, 0, sizeof px);
	glReadPixels(0, 0, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, px);
	for (i = 0; i < 64U * 64U; i++) {
		uint32_t rgb = ((uint32_t)px[4U * i] << 16) |
			       ((uint32_t)px[4U * i + 1U] << 8) |
			       (uint32_t)px[4U * i + 2U];
		if (rgb == 0xffff00U)
			yellow_px++;
	}
	fc = ((uint32_t)px[(32U * 64U + 32U) * 4U] << 16) |
	     ((uint32_t)px[(32U * 64U + 32U) * 4U + 1U] << 8) |
	     (uint32_t)px[(32U * 64U + 32U) * 4U + 2U];
	f1 = ((uint32_t)px[(28U * 64U + 36U) * 4U] << 16) |
	     ((uint32_t)px[(28U * 64U + 36U) * 4U + 1U] << 8) |
	     (uint32_t)px[(28U * 64U + 36U) * 4U + 2U];
	f2 = ((uint32_t)px[(36U * 64U + 36U) * 4U] << 16) |
	     ((uint32_t)px[(36U * 64U + 36U) * 4U + 1U] << 8) |
	     (uint32_t)px[(36U * 64U + 36U) * 4U + 2U];
	f3 = ((uint32_t)px[(36U * 64U + 28U) * 4U] << 16) |
	     ((uint32_t)px[(36U * 64U + 28U) * 4U + 1U] << 8) |
	     (uint32_t)px[(36U * 64U + 28U) * 4U + 2U];
	f4 = ((uint32_t)px[(28U * 64U + 28U) * 4U] << 16) |
	     ((uint32_t)px[(28U * 64U + 28U) * 4U + 1U] << 8) |
	     (uint32_t)px[(28U * 64U + 28U) * 4U + 2U];
	fbg = ((uint32_t)px[(4U * 64U + 4U) * 4U] << 16) |
	      ((uint32_t)px[(4U * 64U + 4U) * 4U + 1U] << 8) |
	      (uint32_t)px[(4U * 64U + 4U) * 4U + 2U];
	fan_ok = (err2 == GL_NO_ERROR && fc == 0xffff00U &&
		  f1 == 0xffff00U && f2 == 0xffff00U &&
		  f3 == 0xffff00U && f4 == 0xffff00U &&
		  fbg != 0xffff00U && yellow_px >= 800U);
	printf("FAZA5_FAN_MESH=%s GLERR=0x%x YELLOW_PX=%u C=%06x Q=%06x/%06x/%06x/%06x BG=%06x\n",
	       fan_ok ? "PASS" : "FAIL", (unsigned)err2, yellow_px, fc, f1, f2, f3, f4, fbg);

	glDeleteBuffers(1, &ibo);
	glDeleteBuffers(1, &vbo);
	glDeleteProgram(prog);
	glDeleteShader(fs);
	glDeleteShader(vs);
	eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroyContext(dpy, ctx);
	eglDestroySurface(dpy, surf);
	eglTerminate(dpy);
	puts((quad_ok && fan_ok) ? "FAZA5_RESULT=PASS" : "FAZA5_RESULT=FAIL");
	return (quad_ok && fan_ok) ? 0 : 1;
}

static float faza6_sin(float x)
{
	const float pi = 3.14159265f;
	float x2, x3, x5, x7;

	while (x > pi) x -= 2.0f * pi;
	while (x < -pi) x += 2.0f * pi;
	x2 = x * x;
	x3 = x2 * x;
	x5 = x3 * x2;
	x7 = x5 * x2;
	return x - x3 / 6.0f + x5 / 120.0f - x7 / 5040.0f;
}

static float faza6_cos(float x)
{
	return faza6_sin(x + 1.57079632f);
}

static void faza6_build_mvp(float *m, float ax, float ay, float aspect)
{
	float cx = faza6_cos(ax), sx = faza6_sin(ax);
	float cy = faza6_cos(ay), sy = faza6_sin(ay);
	/* Column-major MVP: perspective(fov~60deg, aspect, 1..10) * T(0,0,-3.2) * Rx(ax) * Ry(ay) */
	float f = 1.7320508f;
	float fx = f / aspect;
	float r[9];
	int i;

	r[0] = cy;       r[1] = sx * sy; r[2] = -cx * sy;
	r[3] = 0.0f;     r[4] = cx;      r[5] = sx;
	r[6] = sy;       r[7] = -sx * cy; r[8] = cx * cy;

	for (i = 0; i < 16; i++)
		m[i] = 0.0f;
	/* Col 0..2 */
	m[0] = fx * r[0]; m[1] = f * r[1]; m[2] = -1.2222f * r[2]; m[3] = -r[2];
	m[4] = fx * r[3]; m[5] = f * r[4]; m[6] = -1.2222f * r[5]; m[7] = -r[5];
	m[8] = fx * r[6]; m[9] = f * r[7]; m[10] = -1.2222f * r[8]; m[11] = -r[8];
	/* Col 3: translation (0, 0, -3.2) */
	m[12] = 0.0f;
	m[13] = 0.0f;
	m[14] = 3.2f * 1.2222f - 2.2222f;
	m[15] = 3.2f;
}

static uint32_t faza6_px_rgb(const uint8_t *px, uint32_t w, uint32_t x, uint32_t y)
{
	size_t off = ((size_t)y * w + x) * 4U;

	return ((uint32_t)px[off] << 16) | ((uint32_t)px[off + 1U] << 8) | (uint32_t)px[off + 2U];
}

static int faza6_cube_1024x600_test(void)
{
	static const char *vs_src =
		"attribute vec3 pos;\n"
		"uniform mat4 mvp;\n"
		"void main(){ gl_Position = mvp * vec4(pos, 1.0); }\n";
	static const char *fs_src =
		"uniform vec4 rgba;\n"
		"void main(){ gl_FragColor = rgba; }\n";
	static const GLfloat z_near_v[] = {
		-0.35f, -0.35f, -0.5f,
		 0.35f, -0.35f, -0.5f,
		 0.35f,  0.35f, -0.5f,
		-0.35f,  0.35f, -0.5f
	};
	static const GLfloat z_far_v[] = {
		-0.75f, -0.75f,  0.5f,
		 0.75f, -0.75f,  0.5f,
		 0.75f,  0.75f,  0.5f,
		-0.75f,  0.75f,  0.5f
	};
	static const GLushort quad_i[] = { 0, 1, 2, 0, 2, 3 };
	static const GLfloat cube_v[] = {
		-1.0f, -1.0f,  1.0f,   1.0f, -1.0f,  1.0f,   1.0f,  1.0f,  1.0f,  -1.0f,  1.0f,  1.0f,
		-1.0f, -1.0f, -1.0f,   1.0f, -1.0f, -1.0f,   1.0f,  1.0f, -1.0f,  -1.0f,  1.0f, -1.0f
	};
	static const GLushort cube_faces[6][6] = {
		{ 0, 1, 2, 0, 2, 3 }, /* +Z front */
		{ 5, 4, 7, 5, 7, 6 }, /* -Z back */
		{ 1, 5, 6, 1, 6, 2 }, /* +X right */
		{ 4, 0, 3, 4, 3, 7 }, /* -X left */
		{ 3, 2, 6, 3, 6, 7 }, /* +Y top */
		{ 4, 5, 1, 4, 1, 0 }  /* -Y bottom */
	};
	static const GLfloat face_rgb[6][3] = {
		{ 1.0f, 0.2f, 0.2f },
		{ 0.2f, 1.0f, 0.2f },
		{ 0.2f, 0.6f, 1.0f },
		{ 1.0f, 0.85f, 0.1f },
		{ 1.0f, 0.2f, 1.0f },
		{ 0.1f, 1.0f, 1.0f }
	};
	static const EGLint cfg_attr[] = {
		EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
		EGL_NONE
	};
	static const EGLint pbuf64_attr[] = { EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE };
	static const EGLint pbuf1024_attr[] = { EGL_WIDTH, 1024, EGL_HEIGHT, 600, EGL_NONE };
	static const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	static uint8_t px64[64U * 64U * 4U];
	static uint8_t px1024[1024U * 600U * 4U];
	EGLDisplay dpy;
	EGLConfig cfg = NULL;
	EGLint ncfg = 0, maj = 0, min = 0;
	EGLSurface surf64 = EGL_NO_SURFACE, surf1024 = EGL_NO_SURFACE;
	EGLContext ctx = EGL_NO_CONTEXT;
	GLuint vs = 0, fs = 0, prog = 0, vbo = 0;
	GLint a_pos, u_rgba, u_mvp;
	GLenum z_err, c_err = GL_NO_ERROR;
	uint32_t z_mid, z_edge, z_bg;
	uint32_t frame_fg[3] = { 0, 0, 0 }, frame_mid[3] = { 0, 0, 0 }, frame_bg[3] = { 0, 0, 0 };
	int z_ok = 0, cube_ok = 0, f, face;

	dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	if (!eglInitialize(dpy, &maj, &min) ||
	    !eglBindAPI(EGL_OPENGL_ES_API) ||
	    !eglChooseConfig(dpy, cfg_attr, &cfg, 1, &ncfg) || ncfg < 1) {
		printf("FAZA6_EGL=FAIL ERR=0x%x\nFAZA6_RESULT=FAIL\n", (unsigned)eglGetError());
		return 1;
	}
	surf64 = eglCreatePbufferSurface(dpy, cfg, pbuf64_attr);
	surf1024 = eglCreatePbufferSurface(dpy, cfg, pbuf1024_attr);
	ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
	if (surf64 == EGL_NO_SURFACE || surf1024 == EGL_NO_SURFACE ||
	    ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, surf64, surf64, ctx)) {
		printf("FAZA6_CTX=FAIL ERR=0x%x\nFAZA6_RESULT=FAIL\n", (unsigned)eglGetError());
		eglTerminate(dpy);
		return 1;
	}

	vs = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(vs, 1, &vs_src, NULL);
	glCompileShader(vs);
	fs = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(fs, 1, &fs_src, NULL);
	glCompileShader(fs);
	prog = glCreateProgram();
	glAttachShader(prog, vs);
	glAttachShader(prog, fs);
	glLinkProgram(prog);
	glUseProgram(prog);
	a_pos = glGetAttribLocation(prog, "pos");
	u_rgba = glGetUniformLocation(prog, "rgba");
	u_mvp = glGetUniformLocation(prog, "mvp");
	glGenBuffers(1, &vbo);
	glEnableVertexAttribArray((GLuint)a_pos);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);

	/* 1. Z-buffer hardware occlusion test on 64x64 */
	{
		static const GLfloat id_m[16] = {
			1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1
		};
		glViewport(0, 0, 64, 64);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glUniformMatrix4fv(u_mvp, 1, GL_FALSE, id_m);
		/* Draw near green quad FIRST, then far red quad SECOND */
		glBindBuffer(GL_ARRAY_BUFFER, vbo);
		glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(z_near_v), z_near_v, GL_STATIC_DRAW);
		glVertexAttribPointer((GLuint)a_pos, 3, GL_FLOAT, GL_FALSE, 0, (const void *)0);
		glUniform4f(u_rgba, 0.0f, 1.0f, 0.0f, 1.0f);
		glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, quad_i);

		glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(z_far_v), z_far_v, GL_STATIC_DRAW);
		glVertexAttribPointer((GLuint)a_pos, 3, GL_FLOAT, GL_FALSE, 0, (const void *)0);
		glUniform4f(u_rgba, 1.0f, 0.0f, 0.0f, 1.0f);
		glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, quad_i);

		glFinish();
		z_err = glGetError();
		glReadPixels(0, 0, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, px64);
		z_mid = faza6_px_rgb(px64, 64U, 32U, 32U);
		z_edge = faza6_px_rgb(px64, 64U, 12U, 32U);
		z_bg = faza6_px_rgb(px64, 64U, 2U, 2U);
		z_ok = (z_err == GL_NO_ERROR && z_mid == 0x00ff00U &&
			z_edge == 0xff0000U && z_bg == 0x000000U);
		printf("FAZA6_ZBUFFER=%s GLERR=0x%x MID=%06x EDGE=%06x BG=%06x\n",
		       z_ok ? "PASS" : "FAIL", (unsigned)z_err, z_mid, z_edge, z_bg);
	}

	/* 2. Rotating 6-face 3D cube at 1024x600 (3 frames) */
	if (eglMakeCurrent(dpy, surf1024, surf1024, ctx)) {
		glViewport(0, 0, 1024, 600);
		glBindBuffer(GL_ARRAY_BUFFER, vbo);
		glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(cube_v), cube_v, GL_STATIC_DRAW);
		glVertexAttribPointer((GLuint)a_pos, 3, GL_FLOAT, GL_FALSE, 0, (const void *)0);

		for (f = 0; f < 3; f++) {
			float mvp[16];
			uint32_t i, zero_px = 0, nz_px = 0;
			uint32_t zx0 = 1024U, zx1 = 0U, zy0 = 600U, zy1 = 0U;

			faza6_build_mvp(mvp, 0.35f * (float)f, 0.55f * (float)f, 1024.0f / 600.0f);
			glClearColor(0.0f, 0.0f, 0.12f, 1.0f);
			glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp);
			for (face = 0; face < 6; face++) {
				glUniform4f(u_rgba, face_rgb[face][0], face_rgb[face][1],
					    face_rgb[face][2], 1.0f);
				glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, cube_faces[face]);
			}
			glFinish();
			c_err |= glGetError();
			glReadPixels(0, 0, 1024, 600, GL_RGBA, GL_UNSIGNED_BYTE, px1024);
			frame_bg[f] = faza6_px_rgb(px1024, 1024U, 8U, 8U);
			frame_mid[f] = faza6_px_rgb(px1024, 1024U, 512U, 300U);
			for (i = 0; i < 1024U * 600U; i++) {
				uint32_t rgb = ((uint32_t)px1024[4U * i] << 16) |
					       ((uint32_t)px1024[4U * i + 1U] << 8) |
					       (uint32_t)px1024[4U * i + 2U];
				if (rgb == 0U) {
					uint32_t px = i & 1023U, py = i >> 10;
					zero_px++;
					if (px < zx0) zx0 = px;
					if (px > zx1) zx1 = px;
					if (py < zy0) zy0 = py;
					if (py > zy1) zy1 = py;
				} else {
					nz_px++;
				}
				if (rgb != frame_bg[f] && rgb != 0U)
					frame_fg[f]++;
			}
			if (f == 0)
				printf("FAZA6_CUBE_DBG NZ=%u ZERO=%u Q=%06x/%06x/%06x/%06x ZBBOX=%u..%u,%u..%u\n",
				       nz_px, zero_px,
				       faza6_px_rgb(px1024, 1024U, 256U, 150U),
				       faza6_px_rgb(px1024, 1024U, 768U, 150U),
				       faza6_px_rgb(px1024, 1024U, 8U, 592U),
				       faza6_px_rgb(px1024, 1024U, 1016U, 592U),
				       zero_px ? zx0 : 0U, zx1, zero_px ? zy0 : 0U, zy1);
		}
		cube_ok = (c_err == GL_NO_ERROR &&
			   frame_fg[0] > 20000U && frame_fg[1] > 20000U && frame_fg[2] > 20000U &&
			   frame_mid[0] != 0U && frame_mid[1] != 0U &&
			   frame_mid[0] != frame_bg[0] && frame_mid[1] != frame_bg[1] &&
			   frame_fg[0] != frame_fg[2]);
		printf("FAZA6_CUBE_1024x600=%s GLERR=0x%x FG=%u/%u/%u MID=%06x/%06x/%06x BG=%06x\n",
		       cube_ok ? "PASS" : "FAIL", (unsigned)c_err,
		       frame_fg[0], frame_fg[1], frame_fg[2],
		       frame_mid[0], frame_mid[1], frame_mid[2], frame_bg[0]);
	}

	glDeleteBuffers(1, &vbo);
	glDeleteProgram(prog);
	glDeleteShader(fs);
	glDeleteShader(vs);
	eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroyContext(dpy, ctx);
	eglDestroySurface(dpy, surf1024);
	eglDestroySurface(dpy, surf64);
	eglTerminate(dpy);
	puts((z_ok && cube_ok) ? "FAZA6_RESULT=PASS" : "FAZA6_RESULT=FAIL");
	return (z_ok && cube_ok) ? 0 : 1;
}

int main(int argc, char **argv)
{
	const char *dev = "/dev/dri/renderD128";
	const char *stage6_dir = NULL;
	int want_fb = 0, dynamic = 0;
	int ai, fd;
	char name[32], date[32], desc[64];
	struct pd10_drm_version ver;
	struct drm_pd10_sgx_param p0, p1, p2;
	struct drm_pd10_sgx_bo_create bo1, bo2;
	struct drm_pd10_sgx_submit sub;
	struct drm_pd10_sgx_bo_read rd;
	uint32_t rb[PD10_SGX_SUBMIT_MAX_DWORDS];
	uint32_t matched = 0, i;
	const uint32_t c0 = 0x07e0f800U, c1 = 0x001fffe0U;

	if(argc==2 && !strcmp(argv[1],"--pack-ta"))return prepare_ta(-1, false);
 if(argc==2 && !strcmp(argv[1],"--pack-ta-triangle"))return prepare_ta(-1, true);
 if(argc==2 && !strcmp(argv[1],"--faza4"))return faza4_egl_gles2_test();
 if(argc==2 && !strcmp(argv[1],"--faza5"))return faza5_ta_gles2_test();
 if(argc==2 && !strcmp(argv[1],"--faza6"))return faza6_cube_1024x600_test();
 if (argc==2 && !strcmp(argv[1],"--reference")) return reference();
 if (argc==2 && !strcmp(argv[1],"--kms-test")) return run_kms_test();
 if (argc==2 && !strcmp(argv[1],"--kms-xr24-test")) return run_kms_xr24_prime_test();
 for (ai = 1; ai < argc; ai++) {
		if (!strcmp(argv[ai],"--prepare-ta")) dynamic=5;
  else if (!strcmp(argv[ai],"--prepare-ta-triangle")) dynamic=6;
  else if (!strcmp(argv[ai],"--faza2")) dynamic=7;
  else if (!strcmp(argv[ai],"--faza3")) dynamic=8;
  else if (!strcmp(argv[ai],"--ta-3d")) dynamic=9;
  else if (!strcmp(argv[ai],"--stage8")) dynamic=2;
  else if (!strcmp(argv[ai],"--blend")) dynamic=3;
  else if (!strcmp(argv[ai],"--texture")) dynamic=4;
  else if (!strcmp(argv[ai],"--stage7")) dynamic=1;
  else if (strcmp(argv[ai], "--fb") == 0)
			want_fb = 1;
		else if (strcmp(argv[ai], "--stage6") == 0) {
			if (++ai == argc) {
				fprintf(stderr, "--stage6 requires an existing output directory\n");
				return 2;
			}
			stage6_dir = argv[ai];
		} else if (argv[ai][0])
			dev = argv[ai];
	}

	fd = open(dev, O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		printf("DRM_RENDER_TEST=FAIL STAGE=open DEV=%s ERRNO=%d\n", dev, errno);
		return 1;
	}

	memset(&ver, 0, sizeof ver);
	memset(name, 0, sizeof name);
	memset(date, 0, sizeof date);
	memset(desc, 0, sizeof desc);
	ver.name_len = sizeof name - 1;
	ver.name = name;
	ver.date_len = sizeof date - 1;
	ver.date = date;
	ver.desc_len = sizeof desc - 1;
	ver.desc = desc;
	if (ioctl(fd, PD10_DRM_IOCTL_VERSION, &ver) != 0) {
		printf("DRM_RENDER_TEST=FAIL STAGE=version DEV=%s ERRNO=%d\n", dev, errno);
		close(fd);
		return 1;
	}
	name[sizeof name - 1] = 0;
	if (stage6_dir || dynamic) {
		int result;

		if (strcmp(name, "pd10-sgx")) {
			fprintf(stderr, "Stage 6 requires the pd10-sgx render node\n");
			close(fd);
			return 1;
		}
		if(dynamic==9)result=ta_3d_handoff_test(fd);
  else if(dynamic==8)result=faza3_test(fd);
  else if(dynamic==7)result=faza2_test(fd);
  else if(dynamic==5||dynamic==6)result=prepare_ta(fd, dynamic==6);
  else if(dynamic>=2){
   int dir=open("/run/pd10",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
   result=dir<0 ? 1 : frame_run(fd,dir,(unsigned)dynamic-2);
   if(dir>=0)close(dir);
  } else result = dynamic ? stage7(fd) : stage6_test(fd, stage6_dir);
		close(fd);
		return result;
	}

	memset(&p0, 0, sizeof p0);
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_GET_PARAM, &p0) != 0) {
		printf("DRM_RENDER_TEST=FAIL STAGE=get_param0 DEV=%s NAME=%s ERRNO=%d\n",
		       dev, name, errno);
		close(fd);
		return 1;
	}

	memset(&bo1, 0, sizeof bo1);
	bo1.size = 4096U;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo1) != 0) {
		printf("DRM_RENDER_TEST=FAIL STAGE=bo1 DEV=%s ERRNO=%d\n", dev, errno);
		close(fd);
		return 1;
	}

	memset(&bo2, 0, sizeof bo2);
	bo2.size = 16384U;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo2) != 0) {
		(void)close_gem(fd, bo1.handle);
		printf("DRM_RENDER_TEST=FAIL STAGE=bo2 DEV=%s ERRNO=%d\n", dev, errno);
		close(fd);
		return 1;
	}

	memset(&sub, 0, sizeof sub);
	sub.out_handle = bo2.handle;
	sub.out_offset = 0U;
	sub.dword_count = PD10_SGX_SUBMIT_MAX_DWORDS;
	sub.pattern = PD10_SGX_PAT_CHECKER;
	sub.color0 = c0;
	sub.color1 = c1;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_SUBMIT, &sub) != 0) {
		(void)close_gem(fd, bo2.handle);
		(void)close_gem(fd, bo1.handle);
		printf("DRM_RENDER_TEST=FAIL STAGE=submit DEV=%s ERRNO=%d BIF=%08x/%08x IRQ=%u\n",
		       dev, errno, sub.bif_int_stat, sub.bif_fault, sub.irq_hits);
		close(fd);
		return 1;
	}

	memset(rb, 0, sizeof rb);
	memset(&rd, 0, sizeof rd);
	rd.handle = bo2.handle;
	rd.offset = 0U;
	rd.size = (uint32_t)sizeof rb;
	rd.user_ptr = (uint64_t)(uintptr_t)rb;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd) != 0) {
		(void)close_gem(fd, bo2.handle);
		(void)close_gem(fd, bo1.handle);
		printf("DRM_RENDER_TEST=FAIL STAGE=bo_read DEV=%s ERRNO=%d\n", dev, errno);
		close(fd);
		return 1;
	}
	for (i = 0; i < PD10_SGX_SUBMIT_MAX_DWORDS; i++) {
		uint32_t want = (i & 1U) ? c1 : c0;

		if (rb[i] == want)
			matched++;
	}

	memset(&p1, 0, sizeof p1);
	(void)ioctl(fd, DRM_IOCTL_PD10_SGX_GET_PARAM, &p1);
	(void)close_gem(fd, bo2.handle);
	(void)close_gem(fd, bo1.handle);
	memset(&p2, 0, sizeof p2);
	(void)ioctl(fd, DRM_IOCTL_PD10_SGX_GET_PARAM, &p2);

#ifdef __linux__
	if (want_fb) {
		int fb_rc = render_fb_card(fd);
		printf("SGX_FB_CARD=%s RC=%d\n", fb_rc == 0 ? "PASS" : "FAIL", fb_rc);
	}
#else
	(void)want_fb;
#endif
	close(fd);

	if (strcmp(name, "pd10-sgx") != 0 || p0.bif_va_bits != 28U ||
	    bo1.gpu_va < 0x00400000U || bo2.gpu_va < 0x00400000U ||
	    bo1.gpu_va == bo2.gpu_va || bo1.actual_size != 4096U ||
	    bo2.actual_size != 16384U || p1.mm_alloc_pages != 5U ||
	    p2.mm_alloc_pages != 0U || matched != PD10_SGX_SUBMIT_MAX_DWORDS ||
	    sub.irq_hits == 0U || (sub.bif_int_stat & 0x3fffU) != 0U) {
		printf("DRM_RENDER_TEST=FAIL STAGE=verify NAME=%s VA_BITS=%u BO1=%08x/%u BO2=%08x/%u PEAK=%u AFTER=%u SUBMIT=%u/%u BIF=%08x/%08x IRQ=%u\n",
		       name, p0.bif_va_bits, bo1.gpu_va, bo1.actual_size,
		       bo2.gpu_va, bo2.actual_size, p1.mm_alloc_pages, p2.mm_alloc_pages,
		       matched, PD10_SGX_SUBMIT_MAX_DWORDS, sub.bif_int_stat, sub.bif_fault, sub.irq_hits);
		return 1;
	}

	printf("DRM_RENDER_TEST=PASS DEV=%s NAME=%s CORE=%08x/%08x VA_BITS=%u PD=%08x BIF_BANK0=%08x USE_BASE0=%08x BO1=%08x@%08x BO2=%08x@%08x PAGES=%u->%u SUBMIT=PASS(%u/%u) BIF=%08x/%08x IRQ=%u\n",
	       dev, name, p0.core_id, p0.core_rev, p0.bif_va_bits, p0.bif_pd_dma,
	       p0.bif_bank0, p0.use_code_base0, bo1.gpu_va, bo1.dma_addr,
	       bo2.gpu_va, bo2.dma_addr, p1.mm_alloc_pages, p2.mm_alloc_pages,
	       matched, PD10_SGX_SUBMIT_MAX_DWORDS, sub.bif_int_stat, sub.bif_fault, sub.irq_hits);
	return 0;
}
