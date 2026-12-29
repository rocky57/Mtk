/* SPDX-License-Identifier: GPL-2.0-only */
/* MT6575 / PD10 Vcodec, SMI_LARB0/2 M4U, and Hardware JPEG policy & register map.
 *
 * All hardware register bases, offsets, clock IDs, and IRQ numbers are derived
 * directly from PD10 stock binaries (mt6575_m4u.ko, mt6575_vcodec_kernel_driver.ko,
 * idle/proc_clkmgr_detail.txt, idle/irq-after.txt).
 *
 * DORMANT BY DESIGN: pure kernel/host C99 policy header; does not touch hardware.
 */
#ifndef PD10_VCODEC_M4U_H
#define PD10_VCODEC_M4U_H

#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/types.h>
#else
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#endif

/* Physical MMIO bases verified in PD10 stock mt6575_m4u.ko (.data gM4UBaseAddr)
 * and mt6575_vcodec_kernel_driver.ko. */
#define PD10_SMI_COMMON_BASE    0xc0008000U
#define PD10_SMI_LARB0_BASE     0xc2081000U /* 14 ports: JPEG_DEC/JPEG_ENC/DISP/CAM */
#define PD10_SMI_LARB1_BASE     0xc2082000U /* 13 ports: MDP/rotators */
#define PD10_SMI_LARB2_BASE     0xc2083000U /*  6 ports: VDEC/VENC */
#define PD10_SMI_LARB3_BASE     0xc20c1000U /*  3 ports: G3D/G2D/Audio (owned elsewhere) */
#define PD10_VDEC_BASE          0xc2084000U
#define PD10_VENC_BASE          0xc2085000U
#define PD10_MMSYS1_CFG_BASE    0xc2080000U
#define PD10_RDMA0_BASE         0xc2086000U /* stock libmhalmdp.so _ZTV5RDMA0 */
#define PD10_VDO_ROT0_BASE      0xc2088000U /* stock libmhalmdp.so _ZTV7VDOROT0 */
#define PD10_RGB_ROT0_BASE      0xc2089000U /* stock libmhalmdp.so _ZTV7RGBROT0 */
#define PD10_RGB_ROT1_BASE      0xc208b000U /* stock libmhalmdp.so _ZTV7RGBROT1 */
#define PD10_BRZ_BASE           0xc208d000U /* stock libmhalmdp.so _ZTV3BRZ */
#define PD10_JPG_DMA_BASE       0xc208e000U
#define PD10_CRZ_BASE           0xc2093000U /* stock libmhalmdp.so _ZTV3CRZ */
#define PD10_VRZ0_BASE          0xc2094000U /* stock libmhalmdp.so _ZTV4VRZ0 */
#define PD10_IPP_BASE           0xc2095000U /* stock libmhalmdp.so _ZTV3IPP */
#define PD10_PRZ0_BASE          0xc2099000U /* stock libmhalmdp.so _ZTV4PRZ0 */
#define PD10_JPG_CODEC_BASE     0xc209b000U

/* Stock GIC SPI numbers (Linux IRQ - 32; all LEVEL_LOW = 8 in MT6575). */
#define PD10_SPI_JPEG           16U /* stock irq-after.txt: 48 jpeg_driver */
#define PD10_SPI_M4U_LARB0      75U /* stock irq-after.txt: 107 M4U_device */
#define PD10_SPI_M4U_LARB1      77U /* stock irq-after.txt: 109 M4U_device */
#define PD10_SPI_M4U_LARB2      79U /* stock irq-after.txt: 111 M4U_device */
#define PD10_SPI_VDEC           81U /* stock mt6575_vcodec_kernel_driver.ko: 113 */
#define PD10_SPI_VENC           82U /* stock mt6575_vcodec_kernel_driver.ko: 114 */

/* Stock MM1/MM2 clock IDs (verified in idle/proc_clkmgr_dump.txt). */
#define PD10_CLK_MM10_VBUF          64U
#define PD10_CLK_MM10_VDEC          65U
#define PD10_CLK_MM10_VENC          66U
#define PD10_CLK_MM10_LARB2_ACP     67U
#define PD10_CLK_MM10_LARB2_260M    68U
#define PD10_CLK_MM10_LARB2_EMI     69U
#define PD10_CLK_MM10_LARB2_ACP_EMI 70U
#define PD10_CLK_MM10_LARB0_EMI     72U
#define PD10_CLK_MM11_RGB_ROT0     108U
#define PD10_CLK_MM11_JPEG_DMA     120U
#define PD10_CLK_MM11_BRZ_MOUT     121U
#define PD10_CLK_MM11_BRZ          122U
#define PD10_CLK_MM11_JPEG_DEC     123U
#define PD10_CLK_MM11_JPEG_ENC     124U
#define PD10_CLK_MM12_LARB2        134U
#define PD10_CLK_MM12_LARB0_LCD    136U
#define PD10_CLK_MM2_GDC_SHARE     162U

/* SMI common registers (0xC0008000 + offset; stock m4u_invalid_tlb_all / m4u_dump_reg). */
#define PD10_SMI_COM_INV        0x0804U /* write 2 = invalidate all TLBs */
#define PD10_SMI_COM_INV_MASK   0x0808U
#define PD10_SMI_COM_AXI_CTRL   0x0820U

/* Per-LARB SMI + M4U register offsets (stock mt6575_m4u.ko m4u_reg_backup / m4u_clear_intr). */
#define PD10_LARB_STAT          0x0000U
#define PD10_LARB_CON           0x0010U
#define PD10_LARB_CON_SET       0x0024U
#define PD10_LARB_CON_CLR       0x0028U
#define PD10_LARB_OSTD_EN       0x0070U
#define PD10_LARB_BWL_EN        0x0074U
#define PD10_LARB_MMU_EN        0x0200U
#define PD10_LARB_MMU_EN1       0x0204U
#define PD10_M4U_PT_BASE        0x0800U /* 4 KiB aligned short-descriptor page table PA */
#define PD10_M4U_INV            0x0810U
#define PD10_M4U_INV_START      0x0814U
#define PD10_M4U_INV_END        0x0818U
#define PD10_M4U_CTRL           0x08f0U
#define PD10_M4U_IVRP_PADDR     0x08f4U /* 16-byte aligned protect PA */
#define PD10_M4U_MAIN_TAG       0x0900U /* 32 entries, bit 10 = TAG_VALID */
#define PD10_M4U_PRE_TAG        0x0980U /* 32 entries, bit 10 = TAG_VALID */
#define PD10_M4U_TAG_VALID      (1U << 10)
#define PD10_M4U_READ_ENTRY     0x0a00U
#define PD10_M4U_DES_RDATA      0x0a04U
#define PD10_M4U_INT_CONTROL    0x0a10U
#define PD10_M4U_INT_STATUS     0x0a14U
#define PD10_M4U_INT_CLR        0x0a20U /* stock m4u_clear_intr: orr bit 12 (0x1000) */
#define PD10_M4U_INT_CLR_BIT    (1U << 12)
#define PD10_M4U_FAULT_ST       0x0a24U
#define PD10_M4U_FAULT_VA       0x0a28U
#define PD10_M4U_FAULT_PA       0x0a2cU

/* VDEC / VENC status & IRQ registers (verified in stock mt6575_vcodec_kernel_driver.ko:
 * mflexvideo_driver_init 0x18..0x60 & MT6575_Video_ISR 0xb68..0xbc0:
 *   0xc2084010 = VDEC INT_STA (read), 0xc208400c = VDEC INT_ACK (write sta),
 *   0xc2085078 = VENC INT_STA/ACK (write 1 to ack)). */
#define PD10_VDEC_GCON_00       0x0000U
#define PD10_VDEC_GCON_04       0x0004U
#define PD10_VDEC_INT_ACK       0x000cU
#define PD10_VDEC_INT_STA       0x0010U
#define PD10_VENC_CTRL_00       0x0000U
#define PD10_VENC_STA_6C        0x006cU
#define PD10_VENC_INT_STA       0x0078U
#define PD10_VENC_INT_ACK_BIT   1U

/* MT6575 JPG_CODEC (0xc209b000) hardware decoder/encoder register offsets. */
#define PD10_JPG_DEC_FILE_ADDR  0x0000U
#define PD10_JPG_DEC_TBLS_ADDR  0x0004U /* 2 KiB aligned working table PA */
#define PD10_JPG_DEC_SAMP_FAC   0x0008U
#define PD10_JPG_DEC_COMP_ID    0x000cU
#define PD10_JPG_DEC_TOTAL_MCU  0x0010U
#define PD10_JPG_DEC_MCU_ROW    0x0014U
#define PD10_JPG_DEC_DU_ROW(i)  (0x0018U + ((i) << 2))
#define PD10_JPG_DEC_DATA_UNIT(i) (0x0024U + ((i) << 2))
#define PD10_JPG_DEC_CTRL       0x003cU
#define PD10_JPG_DEC_TRIG       0x0040U
#define PD10_JPG_DEC_RST        0x0044U /* write 0 then 0x10001 */
#define PD10_JPG_DEC_FILE_BRP   0x0048U
#define PD10_JPG_DEC_FILE_SIZE  0x004cU
#define PD10_JPG_DEC_QT_ID      0x0070U
#define PD10_JPG_DEC_INT_STA    0x0074U /* bit0=EOF, bit1=BRP, bit2=OVF, bit3=RANGE */
#define PD10_JPG_DEC_STATUS     0x0078U
#define PD10_JPG_DEC_RANGE_EN   0x007cU
#define PD10_JPG_DEC_IDCT_START 0x0080U
#define PD10_JPG_DEC_IDCT_END   0x0084U
#define PD10_JPG_DEC_IDCT_NUM   0x0088U
#define PD10_JPG_DEC_IDCT_SKIP1 0x008cU
#define PD10_JPG_DEC_IDCT_SKIP2 0x0090U
#define PD10_JPG_DEC_MCU_CNT    0x0094U
#define PD10_JPG_DEC_BYTE_OFF   0x0170U

#define PD10_JPG_DEC_RST_REL    0x00010001U
#define PD10_JPG_DEC_INT_EOF    (1U << 0)
#define PD10_JPG_DEC_INT_BRP    (1U << 1)
#define PD10_JPG_DEC_INT_OVF    (1U << 2)
#define PD10_JPG_DEC_INT_RANGE  (1U << 3)
#define PD10_JPG_DEC_INT_CLR    0x0000000fU
#define PD10_JPG_DEC_TBL_ALIGN  2048U
#define PD10_JPG_DEC_TBL_MIN_SZ 4096U

#define PD10_JPG_ENC_RST        0x0100U
#define PD10_JPG_ENC_CTRL       0x0104U
#define PD10_JPG_ENC_QUALITY    0x0108U
#define PD10_JPG_ENC_BLK_NUM    0x010cU
#define PD10_JPG_ENC_BLK_CNT    0x0110U
#define PD10_JPG_ENC_INT_STA    0x011cU
#define PD10_JPG_ENC_DST_ADDR1  0x0120U
#define PD10_JPG_ENC_DMA_ADDR1  0x0124U
#define PD10_JPG_ENC_STALL1     0x0128U
#define PD10_JPG_ENC_IMG_SIZE   0x0154U
#define PD10_JPG_ENC_BYTE_OFF   0x016cU

/* Compact 64 MiB M4U aperture (16384 * 4B = 64 KiB coherent table per LARB)
 * instead of 1 GiB (4 MiB across 4 LARBs) to stay friendly to 512 MiB PD10 RAM. */
#define PD10_M4U_PAGE_SIZE      4096U
#define PD10_M4U_DEFAULT_APERTURE (64ULL * 1024ULL * 1024ULL)
#define PD10_M4U_MAX_APERTURE     (1ULL << 30)
#define PD10_M4U_DEFAULT_ENTRIES  ((size_t)(PD10_M4U_DEFAULT_APERTURE / PD10_M4U_PAGE_SIZE))

static inline unsigned int pd10_m4u_larb_port_count(unsigned int larb)
{
	/* Stock mt6575_m4u.ko .data g4M4UPortCount: {14, 13, 6, 3}. */
	static const unsigned int counts[4] = { 14U, 13U, 6U, 3U };
	return larb < 4U ? counts[larb] : 0U;
}

static inline int pd10_m4u_port_valid(unsigned int larb, unsigned int port)
{
	return larb < 4U && port < pd10_m4u_larb_port_count(larb);
}

static inline int pd10_m4u_pt_aligned(u64 pa)
{
	return pa != 0ULL && pa <= 0xfffff000ULL && (pa & (PD10_M4U_PAGE_SIZE - 1U)) == 0ULL;
}

static inline int pd10_m4u_protect_pa_aligned(u64 pa)
{
	return pa != 0ULL && pa <= 0xfffffff0ULL && (pa & 0xfULL) == 0ULL;
}

static inline int pd10_m4u_pte_flags_ok(u32 flags)
{
	/* ARMv7 short-descriptor small-page entry: bits [1:0] == 0b10 (2), flags in [11:0]. */
	return (flags & ~0xfffU) == 0U && (flags & 3U) == 2U;
}

static inline int pd10_m4u_range_ok(u64 iova, u64 pa, u64 len, u64 aperture)
{
	if (!len || !aperture || aperture > PD10_M4U_MAX_APERTURE ||
	    (aperture & (PD10_M4U_PAGE_SIZE - 1U)) != 0ULL)
		return -EINVAL;
	if (((iova | pa | len) & (PD10_M4U_PAGE_SIZE - 1U)) != 0ULL)
		return -EINVAL;
	if (iova >= aperture || len > aperture - iova)
		return -EINVAL;
	if (pa >= (1ULL << 32) || len > (1ULL << 32) - pa)
		return -EINVAL;
	return 0;
}

static inline int pd10_m4u_map_pages(u32 *pt, u64 aperture, u64 iova, u64 pa, u64 len, u32 flags)
{
	u64 i, n, off;

	if (!pt || !pd10_m4u_pte_flags_ok(flags))
		return -EINVAL;
	if (pd10_m4u_range_ok(iova, pa, len, aperture) != 0)
		return -EINVAL;
	n = len / PD10_M4U_PAGE_SIZE;
	off = iova / PD10_M4U_PAGE_SIZE;
	for (i = 0; i < n; i++) {
		if (pt[off + i] != 0U)
			return -EEXIST;
	}
	for (i = 0; i < n; i++)
		pt[off + i] = (u32)(pa + i * PD10_M4U_PAGE_SIZE) | flags;
	return 0;
}

static inline int pd10_m4u_unmap_pages(u32 *pt, u64 aperture, u64 iova, u64 len)
{
	u64 i, n, off;

	if (!pt)
		return -EINVAL;
	if (pd10_m4u_range_ok(iova, 0ULL, len, aperture) != 0)
		return -EINVAL;
	n = len / PD10_M4U_PAGE_SIZE;
	off = iova / PD10_M4U_PAGE_SIZE;
	for (i = 0; i < n; i++) {
		if (pt[off + i] == 0U)
			return -ENOENT;
	}
	for (i = 0; i < n; i++)
		pt[off + i] = 0U;
	return 0;
}

/* MT6575 Hardware JPEG Decoder baseline SOF0 header parser & geometry calculator.
 * Validates dimensions, component count, and sampling factors before any DMA/HW kick. */
#define PD10_JPEG_MAX_DIM       4096U
#define PD10_JPEG_MAX_SCAN_HDR  (64U * 1024U)

enum pd10_jpeg_fmt {
	PD10_JPEG_FMT_UNKNOWN = 0,
	PD10_JPEG_FMT_GRAY    = 1, /* 1 component (1x1) */
	PD10_JPEG_FMT_YUV444  = 2, /* 3 components (1x1, 1x1, 1x1) */
	PD10_JPEG_FMT_YUV422H = 3, /* 3 components (2x1, 1x1, 1x1) */
	PD10_JPEG_FMT_YUV422V = 4, /* 3 components (1x2, 1x1, 1x1) */
	PD10_JPEG_FMT_YUV420  = 5, /* 3 components (2x2, 1x1, 1x1) */
};

struct pd10_jpeg_geom {
	u32 width;
	u32 height;
	u32 aligned_w;
	u32 aligned_h;
	u32 mcu_per_row;
	u32 mcu_rows;
	u32 total_mcu;
	u32 y_buf_bytes;
	u32 uv_buf_bytes;
	u8 components;
	u8 format; /* enum pd10_jpeg_fmt */
	u8 h_samp[3];
	u8 v_samp[3];
	u8 comp_id[3];
	u8 q_id[3];
};

static inline int pd10_jpeg_header_parse(const u8 *buf, size_t len, struct pd10_jpeg_geom *out)
{
	size_t pos = 2, scan_end;
	int found_sof0 = 0;

	if (!buf || !out || len < 16 || buf[0] != 0xffU || buf[1] != 0xd8U)
		return -EINVAL;
	scan_end = len < PD10_JPEG_MAX_SCAN_HDR ? len : PD10_JPEG_MAX_SCAN_HDR;

	while (pos + 2 <= scan_end) {
		u8 marker;
		u16 seg_len;

		if (buf[pos] != 0xffU)
			return -EINVAL;
		while (pos < scan_end && buf[pos] == 0xffU)
			pos++;
		if (pos >= scan_end)
			return -EINVAL;
		marker = buf[pos++];
		if (marker == 0x00U || marker == 0xd9U)
			return -EINVAL;
		if (marker == 0x01U || (marker >= 0xd0U && marker <= 0xd7U))
			continue;
		if (pos + 2 > scan_end)
			return -EINVAL;
		seg_len = (u16)(((u16)buf[pos] << 8) | buf[pos + 1]);
		if (seg_len < 2 || pos + seg_len > scan_end)
			return -EINVAL;
		/* Reject progressive/lossless/arithmetic SOF markers (MT6575 HW fast path = baseline SOF0). */
		if (marker == 0xc2U || marker == 0xc3U || (marker >= 0xc5U && marker <= 0xcfU && marker != 0xc4U && marker != 0xccU))
			return -EOPNOTSUPP;
		if (marker == 0xc0U) {
			u8 prec, comps, i;
			u32 h, w, max_h = 1, max_v = 1, mcu_w, mcu_h;

			if (seg_len < 8)
				return -EINVAL;
			prec = buf[pos + 2];
			h = ((u32)buf[pos + 3] << 8) | buf[pos + 4];
			w = ((u32)buf[pos + 5] << 8) | buf[pos + 6];
			comps = buf[pos + 7];
			if (prec != 8U || w == 0U || h == 0U || w > PD10_JPEG_MAX_DIM || h > PD10_JPEG_MAX_DIM)
				return -EOPNOTSUPP;
			if (comps != 1U && comps != 3U)
				return -EOPNOTSUPP;
			if ((size_t)seg_len != (size_t)(8U + 3U * comps))
				return -EINVAL;
			for (i = 0; i < 3; i++) {
				out->h_samp[i] = 0;
				out->v_samp[i] = 0;
				out->comp_id[i] = 0;
				out->q_id[i] = 0;
			}
			for (i = 0; i < comps; i++) {
				u8 cid = buf[pos + 8 + 3 * i];
				u8 hv  = buf[pos + 9 + 3 * i];
				u8 qid = buf[pos + 10 + 3 * i];
				u8 hs = (u8)(hv >> 4);
				u8 vs = (u8)(hv & 0x0fU);
				if (hs < 1U || hs > 2U || vs < 1U || vs > 2U || qid > 3U)
					return -EOPNOTSUPP;
				out->comp_id[i] = cid;
				out->h_samp[i] = hs;
				out->v_samp[i] = vs;
				out->q_id[i] = qid;
				if (hs > max_h) max_h = hs;
				if (vs > max_v) max_v = vs;
			}
			if (comps == 1U) {
				if (out->h_samp[0] != 1U || out->v_samp[0] != 1U)
					return -EOPNOTSUPP;
				out->format = PD10_JPEG_FMT_GRAY;
			} else {
				if (out->h_samp[1] != 1U || out->v_samp[1] != 1U ||
				    out->h_samp[2] != 1U || out->v_samp[2] != 1U)
					return -EOPNOTSUPP;
				if (out->h_samp[0] == 1U && out->v_samp[0] == 1U)
					out->format = PD10_JPEG_FMT_YUV444;
				else if (out->h_samp[0] == 2U && out->v_samp[0] == 1U)
					out->format = PD10_JPEG_FMT_YUV422H;
				else if (out->h_samp[0] == 1U && out->v_samp[0] == 2U)
					out->format = PD10_JPEG_FMT_YUV422V;
				else if (out->h_samp[0] == 2U && out->v_samp[0] == 2U)
					out->format = PD10_JPEG_FMT_YUV420;
				else
					return -EOPNOTSUPP;
			}
			mcu_w = max_h * 8U;
			mcu_h = max_v * 8U;
			out->width = w;
			out->height = h;
			out->components = comps;
			out->mcu_per_row = (w + mcu_w - 1U) / mcu_w;
			out->mcu_rows = (h + mcu_h - 1U) / mcu_h;
			out->aligned_w = out->mcu_per_row * mcu_w;
			out->aligned_h = out->mcu_rows * mcu_h;
			out->total_mcu = out->mcu_per_row * out->mcu_rows;
			out->y_buf_bytes = out->aligned_w * out->aligned_h;
			out->uv_buf_bytes = (comps == 1U) ? 0U :
				(out->aligned_w / max_h) * (out->aligned_h / max_v);
			found_sof0 = 1;
			break;
		}
		if (marker == 0xdaU) /* SOS reached before SOF0 */
			break;
		pos += seg_len;
	}

	return found_sof0 ? 0 : -EINVAL;
}

static inline int pd10_jpeg_hw_tbl_aligned(u64 pa)
{
	return pa != 0ULL && pa <= 0xfffff800ULL && (pa & (PD10_JPG_DEC_TBL_ALIGN - 1U)) == 0ULL;
}

static inline u32 pd10_jpeg_hw_file_size_reg(u32 size)
{
	if (!size || size > 0x7fffff00U)
		return 0U;
	return (size + 64U + 31U) & ~31U;
}

static inline int pd10_jpeg_hw_samp_ctrl(u8 fmt, u32 *samp_out, u32 *ctrl_out)
{
	/* Pack DU component selector table (3 bits per DU slot, 10 slots, 4=Y 5=Cb 6=Cr 7=unused). */
	u32 samp, ctrl;

	if (!samp_out || !ctrl_out)
		return -EINVAL;
	switch (fmt) {
	case PD10_JPEG_FMT_GRAY:
		samp = 0x00aaU;
		ctrl = 0x80000000U | (4U << 0) | (7U << 3) | (7U << 6) | (7U << 9) |
		       (7U << 12) | (7U << 15) | (7U << 18) | (7U << 21) | (7U << 24) | (7U << 27);
		break;
	case PD10_JPEG_FMT_YUV444:
		samp = 0x0000U;
		ctrl = (4U << 0) | (5U << 3) | (6U << 6) | (7U << 9) | (7U << 12) |
		       (7U << 15) | (7U << 18) | (7U << 21) | (7U << 24) | (7U << 27);
		break;
	case PD10_JPEG_FMT_YUV422H:
		samp = 0x0400U;
		ctrl = (4U << 0) | (4U << 3) | (5U << 6) | (6U << 9) | (7U << 12) |
		       (7U << 15) | (7U << 18) | (7U << 21) | (7U << 24) | (7U << 27);
		break;
	case PD10_JPEG_FMT_YUV422V:
		samp = 0x0100U;
		ctrl = (4U << 0) | (4U << 3) | (5U << 6) | (6U << 9) | (7U << 12) |
		       (7U << 15) | (7U << 18) | (7U << 21) | (7U << 24) | (7U << 27);
		break;
	case PD10_JPEG_FMT_YUV420:
		samp = 0x0500U;
		ctrl = (4U << 0) | (4U << 3) | (4U << 6) | (4U << 9) | (5U << 12) |
		       (6U << 15) | (7U << 18) | (7U << 21) | (7U << 24) | (7U << 27);
		break;
	default:
		return -EINVAL;
	}
	*samp_out = samp;
	*ctrl_out = ctrl;
	return 0;
}

static inline int pd10_vcodec_reg_offset_ok(u32 slot, u32 offset)
{
	/* Bounded 32-bit aligned MMIO access inside VDEC (0), VENC (1), or JPG_CODEC (2) 4 KiB window. */
	return slot < 3U && offset < 0x1000U && (offset & 3U) == 0U;
}

/* MT6575 Full HD (up to 1920x1088, H.264 Level 4.1) VDEC geometry, DPB planner,
 * and Annex-B H.264 SPS (NAL type 7) Exp-Golomb header parser. */
#define PD10_VDEC_MAX_WIDTH       1920U
#define PD10_VDEC_MAX_HEIGHT      1088U
#define PD10_VDEC_L41_MAX_DPB_MBS 32768U /* H.264 Annex A Level 4.0/4.1 MaxDpbMbs */
#define PD10_VDEC_MAX_DPB_FRAMES  16U
#define PD10_VDEC_MAX_POOL_BYTES  (48U * 1024U * 1024U)

struct pd10_vdec_geom {
	u32 width;
	u32 height;
	u32 aligned_w;
	u32 aligned_h;
	u32 mb_width;
	u32 mb_height;
	u32 mb_count;
	u32 y_bytes;
	u32 uv_bytes;
	u32 frame_bytes;     /* 4 KiB page-aligned YUV420 frame buffer size */
	u32 mv_buf_bytes;    /* 4 KiB page-aligned collocated MV buffer (64 B/MB) */
	u32 dpb_frames;      /* Level 4.1 DPB reference count + 2 (curr/disp) */
	u32 total_dpb_bytes; /* frame_bytes * dpb_frames + mv_buf_bytes */
};

static inline int pd10_vdec_calc_geom(u32 width, u32 height, u32 max_ref,
				      struct pd10_vdec_geom *out)
{
	u32 mb_w, mb_h, mbs, y_b, uv_b, frame_b, mv_b, l41_refs, refs, frames;
	u64 total;

	if (!out || !width || !height || width > PD10_VDEC_MAX_WIDTH ||
	    height > PD10_VDEC_MAX_HEIGHT)
		return -EOPNOTSUPP;
	mb_w = (width + 15U) / 16U;
	mb_h = (height + 15U) / 16U;
	mbs = mb_w * mb_h;
	if (!mbs || mbs > 8160U) /* 120 * 68 = 8160 MBs (1920x1088 Full HD) */
		return -EOPNOTSUPP;

	y_b = (mb_w * 16U) * (mb_h * 16U);
	uv_b = y_b / 2U;
	frame_b = (y_b + uv_b + (PD10_M4U_PAGE_SIZE - 1U)) & ~(PD10_M4U_PAGE_SIZE - 1U);
	mv_b = (mbs * 64U + (PD10_M4U_PAGE_SIZE - 1U)) & ~(PD10_M4U_PAGE_SIZE - 1U);

	l41_refs = PD10_VDEC_L41_MAX_DPB_MBS / mbs;
	if (l41_refs > PD10_VDEC_MAX_DPB_FRAMES)
		l41_refs = PD10_VDEC_MAX_DPB_FRAMES;
	if (l41_refs == 0U)
		l41_refs = 1U;
	refs = (max_ref > 0U && max_ref < l41_refs) ? max_ref : l41_refs;
	frames = refs + 2U; /* reference frames + current decode + display */
	total = (u64)frame_b * (u64)frames + (u64)mv_b;
	if (total > PD10_VDEC_MAX_POOL_BYTES)
		return -ENOMEM;

	out->width = width;
	out->height = height;
	out->aligned_w = mb_w * 16U;
	out->aligned_h = mb_h * 16U;
	out->mb_width = mb_w;
	out->mb_height = mb_h;
	out->mb_count = mbs;
	out->y_bytes = y_b;
	out->uv_bytes = uv_b;
	out->frame_bytes = frame_b;
	out->mv_buf_bytes = mv_b;
	out->dpb_frames = frames;
	out->total_dpb_bytes = (u32)total;
	return 0;
}

struct pd10_h264_bs {
	const u8 *data;
	size_t len;
	size_t bit_pos;
};

static inline int pd10_h264_read_bit(struct pd10_h264_bs *bs, u32 *out)
{
	size_t byte_idx = bs->bit_pos >> 3;
	u32 shift = 7U - (u32)(bs->bit_pos & 7U);

	if (byte_idx >= bs->len)
		return -EINVAL;
	*out = (bs->data[byte_idx] >> shift) & 1U;
	bs->bit_pos++;
	return 0;
}

static inline int pd10_h264_read_bits(struct pd10_h264_bs *bs, u32 n, u32 *out)
{
	u32 val = 0, bit = 0, i;

	if (n > 32U)
		return -EINVAL;
	for (i = 0; i < n; i++) {
		if (pd10_h264_read_bit(bs, &bit) != 0)
			return -EINVAL;
		val = (val << 1) | bit;
	}
	*out = val;
	return 0;
}

static inline int pd10_h264_read_ue(struct pd10_h264_bs *bs, u32 *out)
{
	u32 zeros = 0, bit = 0, suffix = 0;

	while (zeros < 31U) {
		if (pd10_h264_read_bit(bs, &bit) != 0)
			return -EINVAL;
		if (bit)
			break;
		zeros++;
	}
	if (zeros >= 31U)
		return -EINVAL;
	if (zeros > 0U && pd10_h264_read_bits(bs, zeros, &suffix) != 0)
		return -EINVAL;
	*out = ((1U << zeros) - 1U) + suffix;
	return 0;
}

static inline int pd10_h264_read_se(struct pd10_h264_bs *bs, int *out)
{
	u32 code = 0;

	if (pd10_h264_read_ue(bs, &code) != 0)
		return -EINVAL;
	*out = (code & 1U) ? (int)((code + 1U) >> 1) : -(int)(code >> 1);
	return 0;
}

struct pd10_h264_sps_info {
	u8 profile_idc;
	u8 level_idc;
	u32 width;
	u32 height;
	u32 max_num_ref_frames;
	u8 frame_mbs_only;
};

/* Parse Annex-B H.264 stream (start code 00 00 01 or 00 00 00 01) for SPS (NAL type 7). */
static inline int pd10_h264_sps_parse(const u8 *buf, size_t len,
				      struct pd10_h264_sps_info *out)
{
	u8 rbsp[128];
	size_t i = 0, sps_start = 0, rbsp_len = 0;
	int found = 0;
	struct pd10_h264_bs bs;
	u32 tmp = 0, chroma_fmt = 1U, poc_type = 0, n_ref = 0;
	u32 pic_w_mbs = 0, pic_h_map = 0, fmbs = 1U, crop = 0;
	u32 crop_l = 0, crop_r = 0, crop_t = 0, crop_b = 0;
	u32 sub_w = 2U, sub_h = 2U, w, h;

	if (!buf || !out || len < 8)
		return -EINVAL;
	while (i + 4 < len) {
		size_t sc = 0;
		if (buf[i] == 0U && buf[i + 1] == 0U && buf[i + 2] == 1U)
			sc = 3;
		else if (i + 5 < len && buf[i] == 0U && buf[i + 1] == 0U &&
			 buf[i + 2] == 0U && buf[i + 3] == 1U)
			sc = 4;
		if (sc && (buf[i + sc] & 0x1fU) == 7U) {
			sps_start = i + sc + 1;
			found = 1;
			break;
		}
		i++;
	}
	if (!found || sps_start + 4 > len)
		return -EINVAL;

	/* Strip emulation prevention bytes (00 00 03 -> 00 00) until next start code. */
	for (i = sps_start; i < len && rbsp_len < sizeof(rbsp); i++) {
		if (i + 2 < len && buf[i] == 0U && buf[i + 1] == 0U &&
		    (buf[i + 2] == 1U || (i + 3 < len && buf[i + 2] == 0U && buf[i + 3] == 1U)))
			break;
		if (i >= sps_start + 2 && buf[i] == 3U && buf[i - 1] == 0U && buf[i - 2] == 0U)
			continue;
		rbsp[rbsp_len++] = buf[i];
	}
	if (rbsp_len < 4)
		return -EINVAL;

	out->profile_idc = rbsp[0];
	out->level_idc = rbsp[2];
	bs.data = rbsp;
	bs.len = rbsp_len;
	bs.bit_pos = 24; /* skip profile_idc, constraint_flags, level_idc */

	if (pd10_h264_read_ue(&bs, &tmp) != 0) /* seq_parameter_set_id */
		return -EINVAL;
	if (out->profile_idc == 100U || out->profile_idc == 110U ||
	    out->profile_idc == 122U || out->profile_idc == 244U ||
	    out->profile_idc == 44U  || out->profile_idc == 83U  ||
	    out->profile_idc == 86U  || out->profile_idc == 118U ||
	    out->profile_idc == 128U) {
		u32 sep = 0, scaling = 0;
		if (pd10_h264_read_ue(&bs, &chroma_fmt) != 0)
			return -EINVAL;
		if (chroma_fmt == 3U && pd10_h264_read_bit(&bs, &sep) != 0)
			return -EINVAL;
		if (pd10_h264_read_ue(&bs, &tmp) != 0 || /* bit_depth_luma_minus8 */
		    pd10_h264_read_ue(&bs, &tmp) != 0 || /* bit_depth_chroma_minus8 */
		    pd10_h264_read_bit(&bs, &tmp) != 0 || /* qpprime_y_zero_transform_bypass */
		    pd10_h264_read_bit(&bs, &scaling) != 0)
			return -EINVAL;
		if (scaling) {
			u32 cnt = (chroma_fmt != 3U) ? 8U : 12U, k;
			for (k = 0; k < cnt; k++) {
				u32 present = 0;
				if (pd10_h264_read_bit(&bs, &present) != 0)
					return -EINVAL;
				if (present) {
					u32 sz = (k < 6U) ? 16U : 64U, j;
					int last = 8, next = 8, delta = 0;
					for (j = 0; j < sz; j++) {
						if (next != 0) {
							if (pd10_h264_read_se(&bs, &delta) != 0)
								return -EINVAL;
							next = (last + delta + 256) & 255;
						}
						last = (next == 0) ? last : next;
					}
				}
			}
		}
	}
	if (pd10_h264_read_ue(&bs, &tmp) != 0 || /* log2_max_frame_num_minus4 */
	    pd10_h264_read_ue(&bs, &poc_type) != 0)
		return -EINVAL;
	if (poc_type == 0U) {
		if (pd10_h264_read_ue(&bs, &tmp) != 0)
			return -EINVAL;
	} else if (poc_type == 1U) {
		u32 num_ref_poc = 0, k;
		int dummy = 0;
		if (pd10_h264_read_bit(&bs, &tmp) != 0 ||
		    pd10_h264_read_se(&bs, &dummy) != 0 ||
		    pd10_h264_read_se(&bs, &dummy) != 0 ||
		    pd10_h264_read_ue(&bs, &num_ref_poc) != 0 ||
		    num_ref_poc > 256U)
			return -EINVAL;
		for (k = 0; k < num_ref_poc; k++) {
			if (pd10_h264_read_se(&bs, &dummy) != 0)
				return -EINVAL;
		}
	}
	if (pd10_h264_read_ue(&bs, &n_ref) != 0 ||
	    pd10_h264_read_bit(&bs, &tmp) != 0 || /* gaps_in_frame_num */
	    pd10_h264_read_ue(&bs, &pic_w_mbs) != 0 ||
	    pd10_h264_read_ue(&bs, &pic_h_map) != 0 ||
	    pd10_h264_read_bit(&bs, &fmbs) != 0)
		return -EINVAL;
	if (!fmbs && pd10_h264_read_bit(&bs, &tmp) != 0) /* mb_adaptive_frame_field */
		return -EINVAL;
	if (pd10_h264_read_bit(&bs, &tmp) != 0 || /* direct_8x8_inference */
	    pd10_h264_read_bit(&bs, &crop) != 0)
		return -EINVAL;
	if (crop) {
		if (pd10_h264_read_ue(&bs, &crop_l) != 0 ||
		    pd10_h264_read_ue(&bs, &crop_r) != 0 ||
		    pd10_h264_read_ue(&bs, &crop_t) != 0 ||
		    pd10_h264_read_ue(&bs, &crop_b) != 0)
			return -EINVAL;
	}
	if (chroma_fmt == 0U || chroma_fmt == 3U) {
		sub_w = 1U;
		sub_h = 1U;
	} else if (chroma_fmt == 2U) {
		sub_w = 2U;
		sub_h = 1U;
	}
	w = (pic_w_mbs + 1U) * 16U;
	h = (2U - fmbs) * (pic_h_map + 1U) * 16U;
	if (crop) {
		u32 cx = (crop_l + crop_r) * sub_w;
		u32 cy = (crop_t + crop_b) * sub_h * (2U - fmbs);
		if (cx >= w || cy >= h)
			return -EINVAL;
		w -= cx;
		h -= cy;
	}
	out->width = w;
	out->height = h;
	out->max_num_ref_frames = n_ref;
	out->frame_mbs_only = (u8)fmbs;
	return 0;
}

#endif /* PD10_VCODEC_M4U_H */
