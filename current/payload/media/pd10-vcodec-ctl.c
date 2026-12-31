/* SPDX-License-Identifier: GPL-2.0-only */
/* Userspace control & hardware smoke utility for /dev/pd10-vcodec (Stages 3c, 4, 5). */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../module/pd10-vcodec-m4u.h"
#include "../module/pd10-vcodec-uapi.h"
#include "pd10-vcodec-mdp.h"
#include "pd10-yuv-rgb565.h"

/* Exact 1920x1080 High@L4.0 Annex-B H.264 SPS (120x68 MBs, bottom crop 8 px). */
static const uint8_t k_test_h264_sps_1080p[] = {
	0x00, 0x00, 0x00, 0x01, 0x67, 0x64, 0x00, 0x28,
	0xac, 0xe5, 0x01, 0xe0, 0x08, 0x9f, 0x95,
};

static const uint8_t k_test_jpeg_16x16[] = {
	0xff, 0xd8,
	0xff, 0xdb, 0x00, 0x43, 0x00,
	16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
	16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
	16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
	16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
	0xff, 0xc0, 0x00, 0x11, 0x08, 0x00, 0x10, 0x00, 0x10, 0x03,
	0x01, 0x22, 0x00, 0x02, 0x11, 0x00, 0x03, 0x11, 0x00,
	0xff, 0xc4, 0x00, 0x14, 0x00, 0x01,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0xff, 0xc4, 0x00, 0x14, 0x10, 0x01,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0xff, 0xda, 0x00, 0x0c, 0x03, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00,
	0x00, 0x3f, 0x00,
	0x00, 0x0f,
	0xff, 0xd9,
};

static int cmd_selftest(void)
{
	struct pd10_jpeg_geom g;
	struct pd10_h264_sps_info sps;
	struct pd10_vdec_geom vg;
	uint32_t samp = 0, ctrl = 0;
	uint8_t y_blk[16 * 16], uv_blk[16 * 8];
	uint16_t rgb[8 * 8];

	if (pd10_jpeg_header_parse(k_test_jpeg_16x16, sizeof(k_test_jpeg_16x16), &g) != 0)
		return 1;
	if (g.width != 16U || g.height != 16U || g.format != PD10_JPEG_FMT_YUV420 || g.total_mcu != 1U)
		return 2;
	if (pd10_jpeg_hw_samp_ctrl(g.format, &samp, &ctrl) != 0 || samp != 0x0500U)
		return 3;
	if (!pd10_vcodec_reg_offset_ok(PD10_VCODEC_SLOT_VDEC, PD10_VDEC_INT_STA) ||
	    !pd10_vcodec_reg_offset_ok(PD10_VCODEC_SLOT_VENC, PD10_VENC_INT_STA) ||
	    pd10_vcodec_reg_offset_ok(PD10_VCODEC_SLOT_VDEC, 0x1000U))
		return 4;
	if (pd10_h264_sps_parse(k_test_h264_sps_1080p, sizeof(k_test_h264_sps_1080p), &sps) != 0 ||
	    sps.profile_idc != 100U || sps.level_idc != 40U ||
	    sps.width != 1920U || sps.height != 1080U || sps.max_num_ref_frames != 4U)
		return 5;
	if (pd10_vdec_calc_geom(sps.width, sps.height, sps.max_num_ref_frames, &vg) != 0 ||
	    vg.aligned_w != 1920U || vg.aligned_h != 1088U ||
	    vg.frame_bytes != 3133440U || vg.dpb_frames != 6U)
		return 6;
	memset(y_blk, 235, sizeof(y_blk));
	memset(uv_blk, 128, sizeof(uv_blk));
	if (pd10_yuv420_to_rgb565_scale(y_blk, uv_blk, NULL, 16U, 16U, 16U, 16U, rgb, 8U, 8U, 8U) != 0 ||
	    rgb[0] != 0xffffU)
		return 7;
	printf("SELFTEST_OK width=%u height=%u fmt=%u samp=0x%04x ctrl=0x%08x fhd=%ux%u dpb=%u/%u rgb565=0x%04x\n",
	       g.width, g.height, g.format, samp, ctrl,
	       vg.width, vg.height, vg.dpb_frames, vg.frame_bytes, rgb[0]);
	return 0;
}

static int cmd_info(int fd)
{
	struct pd10_vcodec_info info;

	memset(&info, 0, sizeof(info));
	if (ioctl(fd, PD10_VCODEC_IOCTL_INFO, &info) < 0) {
		perror("PD10_VCODEC_IOCTL_INFO");
		return 1;
	}
	printf("ABI=%u CAPS=0x%08x M4U_AP=%u M4U_PAGES=%u IRQ_HITS=%u/%u/%u M4U_FAULTS=%u\n",
	       info.abi_version, info.caps, info.m4u_aperture_bytes, info.m4u_mapped_pages,
	       info.vdec_irq_hits, info.venc_irq_hits, info.jpeg_irq_hits, info.m4u_fault_hits);
	return 0;
}

static int read_slot_reg(int fd, uint32_t slot, uint32_t off, uint32_t *val)
{
	struct pd10_vcodec_reg_req req = {
		.slot = slot,
		.offset = off,
		.value = 0U,
		.flags = PD10_VCODEC_REG_READ,
	};
	if (ioctl(fd, PD10_VCODEC_IOCTL_REG_RW, &req) < 0)
		return -1;
	*val = req.value;
	return 0;
}

static int cmd_vdec_check(int fd)
{
	struct pd10_vcodec_lock_req lk = { .slot = PD10_VCODEC_SLOT_VDEC, .timeout_ms = 500U };
	uint32_t vd0 = 0, vd_sta = 0, ve0 = 0, ve_sta = 0;

	if (ioctl(fd, PD10_VCODEC_IOCTL_HW_LOCK, &lk) < 0) {
		perror("HW_LOCK VDEC");
		return 1;
	}
	if (read_slot_reg(fd, PD10_VCODEC_SLOT_VDEC, PD10_VDEC_GCON_00, &vd0) < 0 ||
	    read_slot_reg(fd, PD10_VCODEC_SLOT_VDEC, PD10_VDEC_INT_STA, &vd_sta) < 0) {
		perror("REG_RW VDEC");
		(void)ioctl(fd, PD10_VCODEC_IOCTL_HW_UNLOCK, &lk);
		return 1;
	}
	(void)ioctl(fd, PD10_VCODEC_IOCTL_HW_UNLOCK, &lk);

	lk.slot = PD10_VCODEC_SLOT_VENC;
	if (ioctl(fd, PD10_VCODEC_IOCTL_HW_LOCK, &lk) < 0) {
		perror("HW_LOCK VENC");
		return 1;
	}
	if (read_slot_reg(fd, PD10_VCODEC_SLOT_VENC, PD10_VENC_CTRL_00, &ve0) < 0 ||
	    read_slot_reg(fd, PD10_VCODEC_SLOT_VENC, PD10_VENC_INT_STA, &ve_sta) < 0) {
		perror("REG_RW VENC");
		(void)ioctl(fd, PD10_VCODEC_IOCTL_HW_UNLOCK, &lk);
		return 1;
	}
	(void)ioctl(fd, PD10_VCODEC_IOCTL_HW_UNLOCK, &lk);

	printf("VDEC_CHECK gcon0=0x%08x int_sta=0x%08x VENC_CHECK ctrl0=0x%08x int_sta=0x%08x\n",
	       vd0, vd_sta, ve0, ve_sta);
	return 0;
}

static int cmd_jpeg_test(int fd, const char *path)
{
	long ps = sysconf(_SC_PAGESIZE);
	size_t page_sz = (ps > 0) ? (size_t)ps : 4096U;
	const uint8_t *src_data = k_test_jpeg_16x16;
	size_t src_len = sizeof(k_test_jpeg_16x16);
	uint8_t *file_buf = NULL;
	struct pd10_jpeg_geom g;
	struct pd10_vcodec_buf_req sbuf = { 0 }, tbuf = { 0 };
	struct pd10_vcodec_lock_req lk = { .slot = PD10_VCODEC_SLOT_JPEG, .timeout_ms = 500U };
	struct pd10_vcodec_jpeg_req jreq;
	void *smap = MAP_FAILED, *tmap = MAP_FAILED;
	size_t i, nz = 0;
	int rc = 1, io_rc;

	if (path) {
		FILE *f = fopen(path, "rb");
		if (!f) {
			perror("fopen");
			return 1;
		}
		if (fseek(f, 0, SEEK_END) != 0) {
			fclose(f);
			return 1;
		}
		long flen = ftell(f);
		if (flen <= 16 || flen > (long)(2U * 1024U * 1024U) || fseek(f, 0, SEEK_SET) != 0) {
			fclose(f);
			fprintf(stderr, "Invalid JPEG file length\n");
			return 1;
		}
		file_buf = malloc((size_t)flen);
		if (!file_buf || fread(file_buf, 1, (size_t)flen, f) != (size_t)flen) {
			free(file_buf);
			fclose(f);
			return 1;
		}
		fclose(f);
		src_data = file_buf;
		src_len = (size_t)flen;
	}

	if (pd10_jpeg_header_parse(src_data, src_len, &g) != 0) {
		fprintf(stderr, "Unsupported/invalid baseline SOF0 JPEG\n");
		goto out;
	}

	sbuf.size = (uint32_t)((src_len + 4095U) & ~4095U);
	tbuf.size = PD10_JPG_DEC_TBL_MIN_SZ;
	if (ioctl(fd, PD10_VCODEC_IOCTL_BUF_ALLOC, &sbuf) < 0 ||
	    ioctl(fd, PD10_VCODEC_IOCTL_BUF_ALLOC, &tbuf) < 0) {
		perror("BUF_ALLOC");
		goto out;
	}

	smap = mmap(NULL, sbuf.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)sbuf.handle * (off_t)page_sz);
	tmap = mmap(NULL, tbuf.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)tbuf.handle * (off_t)page_sz);
	if (smap == MAP_FAILED || tmap == MAP_FAILED) {
		perror("mmap");
		goto out;
	}
	memset(smap, 0, sbuf.size);
	memcpy(smap, src_data, src_len);
	memset(tmap, 0, tbuf.size);

	if (ioctl(fd, PD10_VCODEC_IOCTL_HW_LOCK, &lk) < 0) {
		perror("HW_LOCK JPEG");
		goto out;
	}
	memset(&jreq, 0, sizeof(jreq));
	jreq.src_handle = sbuf.handle;
	jreq.src_size = (uint32_t)src_len;
	jreq.tbl_handle = tbuf.handle;
	jreq.timeout_ms = 500U;
	io_rc = ioctl(fd, PD10_VCODEC_IOCTL_JPEG_DEC, &jreq);
	(void)ioctl(fd, PD10_VCODEC_IOCTL_HW_UNLOCK, &lk);

	for (i = 0; i < PD10_JPG_DEC_TBL_ALIGN; i++) {
		if (((const uint8_t *)tmap)[i] != 0U)
			nz++;
	}
	printf("JPEG_HW rc=%d errno=%d w=%u h=%u int=0x%08x sta=0x%08x mcu=%u brp=0x%08x tbl_nz=%zu\n",
	       io_rc, io_rc < 0 ? errno : 0, g.width, g.height,
	       jreq.int_status, jreq.hw_status, jreq.mcu_cnt, jreq.file_brp, nz);
	rc = (io_rc == 0) ? 0 : 1;
out:
	if (tmap != MAP_FAILED)
		munmap(tmap, tbuf.size);
	if (smap != MAP_FAILED)
		munmap(smap, sbuf.size);
	if (tbuf.handle)
		(void)ioctl(fd, PD10_VCODEC_IOCTL_BUF_FREE, &tbuf);
	if (sbuf.handle)
		(void)ioctl(fd, PD10_VCODEC_IOCTL_BUF_FREE, &sbuf);
	free(file_buf);
	return rc;
}

static int cmd_fhd_check(int fd, const char *path)
{
	long ps = sysconf(_SC_PAGESIZE);
	size_t page_sz = (ps > 0) ? (size_t)ps : 4096U;
	const uint8_t *sps_data = k_test_h264_sps_1080p;
	size_t sps_len = sizeof(k_test_h264_sps_1080p);
	uint8_t *file_buf = NULL;
	struct pd10_h264_sps_info sps;
	struct pd10_vdec_geom vg;
	struct pd10_vcodec_buf_req fbuf = { 0 };
	struct pd10_vcodec_sync_req sreq = { 0 };
	struct pd10_vcodec_lock_req lk = { .slot = PD10_VCODEC_SLOT_VDEC, .timeout_ms = 500U };
	void *fmap = MAP_FAILED;
	uint32_t vd0 = 0, vd_sta = 0;
	int rc = 1;

	if (path) {
		FILE *f = fopen(path, "rb");
		if (!f) {
			perror("fopen");
			return 1;
		}
		file_buf = malloc(65536U);
		if (!file_buf) {
			fclose(f);
			return 1;
		}
		sps_len = fread(file_buf, 1, 65536U, f);
		fclose(f);
		sps_data = file_buf;
	}
	if (pd10_h264_sps_parse(sps_data, sps_len, &sps) != 0) {
		fprintf(stderr, "No valid H.264 Annex-B SPS found\n");
		goto out;
	}
	if (pd10_vdec_calc_geom(sps.width, sps.height, sps.max_num_ref_frames, &vg) != 0) {
		fprintf(stderr, "Resolution %ux%u exceeds MT6575 Full HD limits\n", sps.width, sps.height);
		goto out;
	}

	fbuf.size = vg.frame_bytes;
	if (ioctl(fd, PD10_VCODEC_IOCTL_BUF_ALLOC, &fbuf) < 0) {
		perror("BUF_ALLOC 1080p");
		goto out;
	}
	fmap = mmap(NULL, fbuf.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)fbuf.handle * (off_t)page_sz);
	if (fmap == MAP_FAILED) {
		perror("mmap 1080p");
		goto out;
	}
	memset(fmap, 0x80, vg.y_bytes);
	sreq.handle = fbuf.handle;
	sreq.offset = 0U;
	sreq.size = fbuf.size;
	sreq.dir = PD10_VCODEC_SYNC_TO_DEVICE;
	if (ioctl(fd, PD10_VCODEC_IOCTL_CACHE_SYNC, &sreq) < 0) {
		perror("CACHE_SYNC");
		goto out;
	}
	if (ioctl(fd, PD10_VCODEC_IOCTL_HW_LOCK, &lk) < 0) {
		perror("HW_LOCK VDEC");
		goto out;
	}
	if (read_slot_reg(fd, PD10_VCODEC_SLOT_VDEC, PD10_VDEC_GCON_00, &vd0) == 0 &&
	    read_slot_reg(fd, PD10_VCODEC_SLOT_VDEC, PD10_VDEC_INT_STA, &vd_sta) == 0)
		rc = 0;
	(void)ioctl(fd, PD10_VCODEC_IOCTL_HW_UNLOCK, &lk);

	printf("FHD_CHECK rc=%d profile=%u level=%u res=%ux%u aligned=%ux%u frame_b=%u dpb=%u total_b=%u iova=0x%08x vdec=0x%08x/0x%08x\n",
	       rc, sps.profile_idc, sps.level_idc, vg.width, vg.height,
	       vg.aligned_w, vg.aligned_h, vg.frame_bytes, vg.dpb_frames,
	       vg.total_dpb_bytes, fbuf.iova, vd0, vd_sta);
out:
	if (fmap != MAP_FAILED)
		munmap(fmap, fbuf.size);
	if (fbuf.handle)
		(void)ioctl(fd, PD10_VCODEC_IOCTL_BUF_FREE, &fbuf);
	free(file_buf);
	return rc;
}

static int cmd_mdp_test(void)
{
	struct pd10_vcodec_ctx ctx;
	struct pd10_vcodec_buf sbuf = { 0 }, dbuf = { 0 };
	uint8_t *sp, *dp;
	uint32_t i, nz = 0, p0 = 0;
	int rc;

	rc = pd10_vcodec_open(&ctx);
	if (rc != 0) {
		fprintf(stderr, "MDP_TEST open failed: %d\n", rc);
		return 1;
	}
	if (!(ctx.info.caps & PD10_VCODEC_CAP_MDP_BLIT)) {
		printf("MDP_TEST SKIP caps=0x%08x\n", ctx.info.caps);
		pd10_vcodec_close(&ctx);
		return 0;
	}
	if (pd10_vcodec_buf_alloc(&ctx, 4096U, &sbuf) != 0 ||
	    pd10_vcodec_buf_alloc(&ctx, 4096U, &dbuf) != 0) {
		fprintf(stderr, "MDP_TEST alloc failed\n");
		rc = 1;
		goto out;
	}
	sp = (uint8_t *)sbuf.map;
	dp = (uint8_t *)dbuf.map;
	memset(sp, 81, 256U);
	memset(sp + 256U, 90, 64U);
	memset(sp + 320U, 240, 64U);
	memset(dp, 0, 2048U);
	rc = pd10_vcodec_mdp_i420_to_rgb565(&ctx, &sbuf, &dbuf, 16U, 16U, 32U, 32U, 250U);
	for (i = 0; i < 2048U; i++)
		if (dp[i] != 0U)
			nz++;
	p0 = (uint32_t)dp[0] | ((uint32_t)dp[1] << 8) | ((uint32_t)dp[2] << 16) | ((uint32_t)dp[3] << 24);
	printf("MDP_TEST rc=%d pix_nz=%u p0=0x%08x caps=0x%08x\n", rc, nz, p0, ctx.info.caps);
	rc = (rc == 0 && nz == 2048U) ? 0 : 1;
out:
	pd10_vcodec_buf_free(&ctx, &dbuf);
	pd10_vcodec_buf_free(&ctx, &sbuf);
	pd10_vcodec_close(&ctx);
	return rc;
}

int main(int argc, char **argv)
{
	const char *cmd = (argc > 1) ? argv[1] : "info";
	int fd, rc;

	if (strcmp(cmd, "--selftest") == 0)
		return cmd_selftest();
	if (strcmp(cmd, "mdp-test") == 0 || strcmp(cmd, "--mdp-test") == 0)
		return cmd_mdp_test();

	fd = open("/dev/pd10-vcodec", O_RDWR);
	if (fd < 0) {
		perror("/dev/pd10-vcodec");
		return 1;
	}
	if (strcmp(cmd, "info") == 0)
		rc = cmd_info(fd);
	else if (strcmp(cmd, "vdec-check") == 0)
		rc = cmd_vdec_check(fd);
	else if (strcmp(cmd, "jpeg-test") == 0)
		rc = cmd_jpeg_test(fd, (argc > 2) ? argv[2] : NULL);
	else if (strcmp(cmd, "fhd-check") == 0)
		rc = cmd_fhd_check(fd, (argc > 2) ? argv[2] : NULL);
	else {
		fprintf(stderr, "Usage: %s [--selftest|info|vdec-check|jpeg-test [file.jpg]|fhd-check [file.h264]]\n", argv[0]);
		rc = 2;
	}
	close(fd);
	return rc;
}
