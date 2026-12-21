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

int main(int argc, char **argv)
{
	const char *dev = "/dev/dri/renderD128";
	int want_fb = 0;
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

	for (ai = 1; ai < argc; ai++) {
		if (strcmp(argv[ai], "--fb") == 0)
			want_fb = 1;
		else if (argv[ai][0])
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
