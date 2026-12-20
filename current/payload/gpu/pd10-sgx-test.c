/* SPDX-License-Identifier: GPL-2.0-only */
/* Minimal static DRM render-node self-test for MT6575 SGX531 Stage-4b.
 * Verifies /dev/dri/renderD128 VERSION, GET_PARAM, GEM BO_CREATE (28-bit BIF VA),
 * and GEM_CLOSE cleanup without claiming 3D OpenGL ES rendering. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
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

int main(int argc, char **argv)
{
	const char *dev = (argc > 1 && argv[1][0]) ? argv[1] : "/dev/dri/renderD128";
	int fd = open(dev, O_RDWR | O_CLOEXEC);
	char name[32], date[32], desc[64];
	struct pd10_drm_version ver;
	struct drm_pd10_sgx_param p0, p1, p2;
	struct drm_pd10_sgx_bo_create bo1, bo2;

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

	memset(&p1, 0, sizeof p1);
	(void)ioctl(fd, DRM_IOCTL_PD10_SGX_GET_PARAM, &p1);
	(void)close_gem(fd, bo2.handle);
	(void)close_gem(fd, bo1.handle);
	memset(&p2, 0, sizeof p2);
	(void)ioctl(fd, DRM_IOCTL_PD10_SGX_GET_PARAM, &p2);
	close(fd);

	if (strcmp(name, "pd10-sgx") != 0 || p0.bif_va_bits != 28U ||
	    bo1.gpu_va < 0x00400000U || bo2.gpu_va < 0x00400000U ||
	    bo1.gpu_va == bo2.gpu_va || bo1.actual_size != 4096U ||
	    bo2.actual_size != 16384U || p1.mm_alloc_pages != 5U ||
	    p2.mm_alloc_pages != 0U) {
		printf("DRM_RENDER_TEST=FAIL STAGE=verify NAME=%s VA_BITS=%u BO1=%08x/%u BO2=%08x/%u PEAK=%u AFTER=%u\n",
		       name, p0.bif_va_bits, bo1.gpu_va, bo1.actual_size,
		       bo2.gpu_va, bo2.actual_size, p1.mm_alloc_pages, p2.mm_alloc_pages);
		return 1;
	}

	printf("DRM_RENDER_TEST=PASS DEV=%s NAME=%s CORE=%08x/%08x VA_BITS=%u PD=%08x BIF_BANK0=%08x USE_BASE0=%08x BO1=%08x@%08x BO2=%08x@%08x PAGES=%u->%u\n",
	       dev, name, p0.core_id, p0.core_rev, p0.bif_va_bits, p0.bif_pd_dma,
	       p0.bif_bank0, p0.use_code_base0, bo1.gpu_va, bo1.dma_addr,
	       bo2.gpu_va, bo2.dma_addr, p1.mm_alloc_pages, p2.mm_alloc_pages);
	return 0;
}
