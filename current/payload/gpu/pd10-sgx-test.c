/* SPDX-License-Identifier: GPL-2.0-only */
/* Static DRM render-node + Stage-5b GPU submit self-test for MT6575 SGX531.
 * Verifies /dev/dri/renderD128 VERSION, GET_PARAM, GEM BO_CREATE (28-bit BIF VA),
 * DRM_IOCTL_PD10_SGX_SUBMIT (hardware USSE ST -> BIF MMU -> GEM BO), BO_READ pixel
 * readback, and GEM_CLOSE cleanup. Pass --fb on PD10 to render and blit a 128x128
 * SGX531 hardware-generated RGB565 test card onto /dev/fb0. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/fb.h>
#include <sys/mman.h>
#endif
#include "../module/pd10-sgx-uapi.h"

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

static int stage6_test(int fd, const char *directory)
{
	const uint32_t scenes[] = {PD10_SGX_RENDER3D_CLEAR, PD10_SGX_RENDER3D_RED,
				   PD10_SGX_RENDER3D_GREEN, PD10_SGX_RENDER3D_RED,
				   PD10_SGX_RENDER3D_GREEN};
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
	for (i = 0; i < sizeof(scenes) / sizeof(scenes[0]); i++) {
		struct drm_pd10_sgx_render3d render = {.out_handle = bo.handle, .scene = scenes[i]};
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
		       scenes[i], err, render.irq_hits, render.event_status,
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
		bad = stage6_bad_pixels(pixels, scenes[i]);
		printf("STAGE6_READBACK SCENE=%u NONZERO=%u/%zu BAD_PIXELS=%u\n",
		       scenes[i], nonzero, sizeof(pixels) / sizeof(pixels[0]), bad);
		if (err) {
			if (err == ETIMEDOUT && scenes[i] == PD10_SGX_RENDER3D_CLEAR &&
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
	if (!busy)
		tile = stage6_pbe_tile(fd, bo.handle, pixels, PD10_SGX_RENDER3D_PBE_TILE);
	printf("STAGE6_SUMMARY CLEAR_OK=%d TRIANGLES_OK=%u/4 TILE=%s\n",
	       clear_ok, triangles_ok, busy ? "SKIP_BUSY" : tile ? "FAIL" : "PASS");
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
/* b159 verified 64x64 PB geometry. No new PBE pitch or texture encoding.
 * Reuse 16 independent GPU images across a 16x10 grid in CPU memory. */
static const uint32_t palette[16] = {
 0x185885,0x236b98,0x2386a8,0x22a7af,0x25c1b1,0x64dbc1,0x94efcc,0xffda93,
 0xffae78,0xf68175,0xd86089,0xb05aa8,0x895bbf,0x6554ac,0x45438f,0x333676
};

static int mosaic(int fd, int dir)
{
 struct pd10_sgx_caps caps={.version=PD10_SGX_ABI};
 struct pd10_sgx_stats stats={.version=PD10_SGX_ABI};
 struct pd10_sgx_batch b={.version=PD10_SGX_ABI,.count=4};
 uint32_t raw[4096];
 uint16_t (*atlas)[4096]=calloc(16,sizeof *atlas);
 uint16_t *storage=calloc(1024*600+2,sizeof *storage);
 struct timespec start,stop;
 unsigned base=0,allocated=0,bad=0;
 int rc=1;
 const char *phase="alloc";
 if (!atlas || !storage) goto done;
 storage[0]=storage[1024*600+1]=0x55aa;
 uint16_t *frame=storage+1;
 phase="caps";
 if(ioctl(fd,DRM_IOCTL_PD10_SGX_GET_CAPS,&caps) || caps.side!=64 ||
    !(caps.flags&PD10_SGX_CAP_TRI64) || caps.max_jobs<4) goto done;
 phase="create";
 for(;allocated<4;allocated++){
  struct drm_pd10_sgx_bo_create bo={.size=sizeof raw};
  if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_CREATE,&bo)) goto done;
  b.jobs[allocated].handle=bo.handle;
 }
 if(clock_gettime(CLOCK_MONOTONIC,&start)) goto done;
 for(;base<16;base+=4){
  for(unsigned i=0;i<4;i++){
   struct pd10_sgx_triangle *t=&b.jobs[i];
   unsigned lo=4+(base+i)%9,hi=64-lo;
   t->rgb=palette[base+i];
   t->xy[0]=t->xy[3]=t->xy[4]=t->xy[5]=lo;
   t->xy[1]=t->xy[2]=hi;
  }
  phase="batch";
  b.completed=0;
  if(ioctl(fd,DRM_IOCTL_PD10_SGX_RENDER_BATCH,&b) || b.completed!=4) goto done;
  for(unsigned i=0;i<4;i++){
   struct drm_pd10_sgx_bo_read r={.handle=b.jobs[i].handle,.size=sizeof raw,.user_ptr=(uintptr_t)raw};
   phase="read";
   if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_READ,&r)) goto done;
   unsigned lo=b.jobs[i].xy[0],fg=b.jobs[i].rgb;
   for(unsigned p=0;p<4096;p++){
    unsigned x=p%64,y=p/64,c=raw[p]&0xffffff;
    int near=x>=lo && y>=lo;
    if(near && x+y==63) bad+=c!=fg && c!=255;
    else bad+=c!=(near && x+y<63 ? fg : 255);
    atlas[base+i][p]=ui565(c);
   }
   phase="pixels";
   if(bad) goto done;
  }
 }
 phase="stats";
 if(ioctl(fd,DRM_IOCTL_PD10_SGX_GET_STATS,&stats) || !stats.last_irq) goto done;
 printf("GPU_TRIANGLES=16 BAD_PIXELS=0 LAST_IRQ=%u GEM_BYTES=65536\n",stats.last_irq);
 for(unsigned row=0;row<10;row++)
  for(unsigned col=0;col<16;col++){
   const uint16_t *src=atlas[(col+row*2)%16];
   for(unsigned y=0;y<(row==9?24U:64U);y++)
    for(unsigned x=0;x<64;x++)
     frame[(row*64+y)*1024+col*64+x]=src[(row%2?63-y:y)*64+(col%2?63-x:x)];
  }
 phase="layout";
 if(storage[0]!=0x55aa || storage[1024*600+1]!=0x55aa) goto done;
 for(unsigned p=0;p<1024*600;p++){
  unsigned x=p%1024,y=p/1024;
  unsigned u=x%128,v=y%128;
  if(u>=64)u=127-u;
  if(v>=64)v=127-v;
  if(frame[p]!=atlas[(x/64+2*(y/64))%16][v*64+u]) goto done;
 }
 if(clock_gettime(CLOCK_MONOTONIC,&stop)) goto done;
 phase="publish";
 int out=openat(dir,"mosaic.tmp",O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
 if(out<0) goto done;
 ssize_t written=write(out,frame,1024*600*2);
 if(close(out) || written!=1024*600*2 ||
    renameat(dir,"mosaic.tmp",dir,"mosaic.rgb565")){
  unlinkat(dir,"mosaic.tmp",0);
  goto done;
 }
 printf("MOSAIC=PASS SIZE=1024x600 CELLS=160 LAST_ROWS=24 CPU_COMPOSE=PASS TOTAL_MS=%ld\n",
        (long)(stop.tv_sec-start.tv_sec)*1000+(stop.tv_nsec-start.tv_nsec)/1000000);
 rc=0;
done:
 if(rc) printf("MOSAIC=FAIL PHASE=%s BASE=%u BAD_PIXELS=%u\n",phase,base,bad);
 while(allocated) close_gem(fd,b.jobs[--allocated].handle);
 free(storage);
 free(atlas);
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

	if (argc==2 && !strcmp(argv[1],"--reference")) return reference();
 for (ai = 1; ai < argc; ai++) {
		if (!strcmp(argv[ai],"--stage8")) dynamic=2;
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
		if(dynamic==2){
   int dir=open("/run/pd10",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
   result=dir<0 ? 1 : mosaic(fd,dir);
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
