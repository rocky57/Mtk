// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 / PD10 Vcodec + LARB0/LARB2 M4U + HW-JPEG active driver (Stages 3c, 4, 5).
 *
 * Architecture:
 * - Owns /dev/pd10-vcodec misc char device with per-fd ownership tracking so
 *   crashed clients automatically disable slot IRQs, release HW locks, unmap
 *   M4U pages, and free DMA coherent buffers on close().
 * - Default DMA mode is physical bypass (LARB0/LARB2 MMU_EN == 0); LARB2 M4U
 *   translation remains opt-in via DT ("yecon,m4u-enable" + "mediatek,pte-flags").
 * - Supports Stage 3c HW JPEG baseline SOF0 decode via JPG_CODEC (0xc209b000)
 *   + SPI 16 IRQ, Stage 4 M4U/mmap/buffer lifecycle, and Stage 5 bounded VDEC/VENC
 *   MMIO register I/O + verified stock IRQ ACK (0xc2084010/0x0c, 0xc2085078).
 * - Never touches shared SMI_LARB3 (G2D/SGX/Audio).
 */
#include <linux/atomic.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include <linux/wait.h>

#include "pd10-vcodec-m4u.h"
#include "pd10-vcodec-uapi.h"

#define PD10_VCODEC_MAX_BUFS    32U
#define PD10_VCODEC_MAX_BUF_SZ  (8U * 1024U * 1024U)
#define PD10_VCODEC_MAX_TMO_MS  5000U
#define PD10_VCODEC_SELFTEST_MS 150U

static bool selftest = true;
module_param(selftest, bool, 0444);
MODULE_PARM_DESC(selftest, "Run boot-time JPEG/MDP/VDEC hardware selftest matrix");

/* Verified 152-byte ISO/IEC 10918-1 baseline SOF0 16x16 YUV420 JPEG (1 MCU: 4Y+Cb+Cr). */
static const u8 pd10_jpeg_selftest_vec[] = {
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

struct pd10_vcodec_buf {
	bool in_use;
	bool busy;
	struct file *owner;
	void *cpu;
	dma_addr_t dma;
	u32 size;
	u32 iova;
	bool m4u_mapped;
};

struct pd10_vcodec_slot {
	struct mutex lock;
	struct file *owner;
	wait_queue_head_t wq;
	atomic_t irq_seq;
	atomic_t irq_hits;
	atomic_t spurious;
	u32 last_status;
	int irq;
	bool irq_registered;
	bool irq_enabled;
	bool in_selftest;
};

struct pd10_vcodec_drv {
	struct device *dev;
	struct miscdevice misc;
	void __iomem *vdec;
	void __iomem *venc;
	void __iomem *larb2;
	void __iomem *larb0;
	void __iomem *jpg_dma;
	void __iomem *jpg_codec;
	void __iomem *smi_common;
	struct clk_bulk_data *clks;
	int nclks;
	struct mutex clk_lock;
	unsigned int clk_users;

	struct pd10_vcodec_slot slots[PD10_VCODEC_SLOT_COUNT];

	/* Optional compact 64 MiB LARB2 M4U page table (stays OFF unless opted in). */
	struct mutex m4u_lock;
	bool m4u_opt_in;
	bool m4u_active;
	u32 m4u_pte_flags;
	u32 *m4u_pt_cpu;
	dma_addr_t m4u_pt_dma;
	void *m4u_prot_cpu;
	dma_addr_t m4u_prot_dma;
	u32 m4u_old_pt;
	u32 m4u_mapped_pages;
	u32 m4u_next_iova;
	int m4u_irq;
	bool m4u_irq_registered;
	atomic_t m4u_fault_hits;

	struct mutex buf_lock;
	u64 buf_total_bytes;
	struct pd10_vcodec_buf bufs[PD10_VCODEC_MAX_BUFS];

	/* Probe-time 1-boot diagnostic telemetry (exported via sysfs vcodec_info). */
	bool clk_ok;
	bool m4u_pt_ok;
	bool jpeg_parse_ok;
	bool fhd_buf_ok;
	bool dev_registered;
	bool mtx_ok[6];
	u32 fhd_frame_bytes, fhd_dpb_frames, fhd_dpb_bytes, fhd_dma_lo;
	bool fhd_m4u_map_ok;
	u32 vdec_00, vdec_04, vdec_ack, vdec_sta;
	u32 venc_00, venc_6c, venc_sta;
	u32 larb2_stat, larb2_con, larb2_mmu;
	u32 larb0_stat, larb0_con, larb0_mmu;
	u32 jpg_dma_00, jpg_dma_0c;
	u32 jpg_st_int, jpg_st_hw, jpg_st_mcu, jpg_st_brp, jpg_st_tbl_nz;
	u32 jpg_st_irqs;
	bool jpg_st_timeout;
};

static int pd10_vcodec_clk_get(struct pd10_vcodec_drv *v)
{
	int ret = 0;

	mutex_lock(&v->clk_lock);
	if (v->clk_users == 0U) {
		ret = clk_bulk_prepare_enable(v->nclks, v->clks);
		if (ret) {
			mutex_unlock(&v->clk_lock);
			return ret;
		}
	}
	v->clk_users++;
	mutex_unlock(&v->clk_lock);
	return 0;
}

static void pd10_vcodec_clk_put(struct pd10_vcodec_drv *v)
{
	mutex_lock(&v->clk_lock);
	if (v->clk_users > 0U) {
		v->clk_users--;
		if (v->clk_users == 0U)
			clk_bulk_disable_unprepare(v->nclks, v->clks);
	}
	mutex_unlock(&v->clk_lock);
}

static irqreturn_t pd10_vcodec_vdec_isr(int irq, void *dev_id)
{
	struct pd10_vcodec_drv *v = dev_id;
	struct pd10_vcodec_slot *sl = &v->slots[PD10_VCODEC_SLOT_VDEC];
	u32 sta;

	if (!READ_ONCE(sl->owner) && !READ_ONCE(sl->in_selftest)) {
		atomic_inc(&sl->spurious);
		disable_irq_nosync(irq);
		return IRQ_HANDLED;
	}
	/* Stock MT6575_Video_ISR: read 0xc2084010 (STA), write sta to 0xc208400c (ACK). */
	sta = readl(v->vdec + PD10_VDEC_INT_STA);
	WRITE_ONCE(sl->last_status, sta);
	writel(sta, v->vdec + PD10_VDEC_INT_ACK);
	atomic_inc(&sl->irq_hits);
	atomic_inc(&sl->irq_seq);
	wake_up_interruptible(&sl->wq);
	return IRQ_HANDLED;
}

static irqreturn_t pd10_vcodec_venc_isr(int irq, void *dev_id)
{
	struct pd10_vcodec_drv *v = dev_id;
	struct pd10_vcodec_slot *sl = &v->slots[PD10_VCODEC_SLOT_VENC];
	u32 sta;

	if (!READ_ONCE(sl->owner) && !READ_ONCE(sl->in_selftest)) {
		atomic_inc(&sl->spurious);
		disable_irq_nosync(irq);
		return IRQ_HANDLED;
	}
	/* Stock MT6575_Video_ISR: read 0xc2085078, write 1 to 0xc2085078 to ACK. */
	sta = readl(v->venc + PD10_VENC_INT_STA);
	WRITE_ONCE(sl->last_status, sta);
	writel(PD10_VENC_INT_ACK_BIT, v->venc + PD10_VENC_INT_STA);
	atomic_inc(&sl->irq_hits);
	atomic_inc(&sl->irq_seq);
	wake_up_interruptible(&sl->wq);
	return IRQ_HANDLED;
}

static irqreturn_t pd10_vcodec_jpeg_isr(int irq, void *dev_id)
{
	struct pd10_vcodec_drv *v = dev_id;
	struct pd10_vcodec_slot *sl = &v->slots[PD10_VCODEC_SLOT_JPEG];
	u32 sta;

	if ((!READ_ONCE(sl->owner) && !READ_ONCE(sl->in_selftest)) || !v->jpg_codec) {
		atomic_inc(&sl->spurious);
		disable_irq_nosync(irq);
		return IRQ_HANDLED;
	}
	sta = readl(v->jpg_codec + PD10_JPG_DEC_INT_STA);
	WRITE_ONCE(sl->last_status, sta);
	/* MT6575 JPG_CODEC ACK sequence: write 0 then 0xf to +0x74. */
	writel(0U, v->jpg_codec + PD10_JPG_DEC_INT_STA);
	writel(PD10_JPG_DEC_INT_CLR, v->jpg_codec + PD10_JPG_DEC_INT_STA);
	atomic_inc(&sl->irq_hits);
	atomic_inc(&sl->irq_seq);
	wake_up_interruptible(&sl->wq);
	return IRQ_HANDLED;
}

static irqreturn_t pd10_vcodec_m4u_isr(int irq, void *dev_id)
{
	struct pd10_vcodec_drv *v = dev_id;
	u32 st = readl(v->larb2 + PD10_M4U_FAULT_ST);

	if (!st)
		return IRQ_NONE;
	atomic_inc(&v->m4u_fault_hits);
	dev_err_ratelimited(v->dev, "LARB2 M4U fault st=%08x va=%08x pa=%08x\n",
			    st, readl(v->larb2 + PD10_M4U_FAULT_VA),
			    readl(v->larb2 + PD10_M4U_FAULT_PA));
	/* Stock mt6575_m4u.ko m4u_clear_intr: set bit 12 in +0xA20. */
	writel(readl(v->larb2 + PD10_M4U_INT_CLR) | PD10_M4U_INT_CLR_BIT,
	       v->larb2 + PD10_M4U_INT_CLR);
	return IRQ_HANDLED;
}

static int pd10_vcodec_m4u_flush_locked(struct pd10_vcodec_drv *v)
{
	int i;
	u32 tag = 0;

	if (!v->smi_common || !v->larb2)
		return -ENODEV;
	dma_wmb();
	writel(2U, v->smi_common + PD10_SMI_COM_INV);
	(void)readl(v->smi_common + PD10_SMI_COM_INV);
	for (i = 0; i < 32; i++) {
		int ret = readl_poll_timeout_atomic(
			v->larb2 + PD10_M4U_MAIN_TAG + 4 * i,
			tag, !(tag & PD10_M4U_TAG_VALID), 10, 20000);
		if (ret)
			return ret;
	}
	return 0;
}

static void pd10_jpg_dec_hw_reset(void __iomem *base)
{
	writel(0U, base + PD10_JPG_DEC_RST);
	writel(PD10_JPG_DEC_RST_REL, base + PD10_JPG_DEC_RST);
	writel(0U, base + PD10_JPG_DEC_INT_STA);
	writel(0x7U, base + PD10_JPG_DEC_INT_STA);
	(void)readl(base + PD10_JPG_DEC_INT_STA);
}

static size_t pd10_jpeg_find_sos_data(const u8 *buf, size_t len);

static void pd10_jpg_dec_write_du_regs(void __iomem *base, const struct pd10_jpeg_geom *g)
{
	u32 i;

	for (i = 0; i < g->components && i < 3U; i++) {
		u32 du_per_mcu = (u32)g->h_samp[i] * (u32)g->v_samp[i];
		u32 total_du = g->total_mcu * du_per_mcu;
		u32 du_per_row = g->mcu_per_row * du_per_mcu;

		writel(total_du > 0U ? total_du - 1U : 0U, base + PD10_JPG_DEC_DATA_UNIT(i));
		writel(du_per_row, base + PD10_JPG_DEC_DU_ROW(i));
	}
}

/* Execute a single bounded MT6575 HW JPEG baseline decode kick (caller holds JPEG slot lock & clocks). */
static int pd10_vcodec_jpeg_run_hw(struct pd10_vcodec_drv *v,
				   const u8 *src_cpu, dma_addr_t src_dma, u32 src_size,
				   dma_addr_t tbl_dma, u32 timeout_ms,
				   u32 *int_sta_out, u32 *hw_sta_out,
				   u32 *mcu_cnt_out, u32 *file_brp_out,
				   bool *timed_out_out)
{
	struct pd10_vcodec_slot *sl = &v->slots[PD10_VCODEC_SLOT_JPEG];
	struct pd10_jpeg_geom g;
	u32 samp = 0, ctrl = 0, fsz_reg, comp_id, qt_id, file_pa;
	int seq, ret;
	long rem;

	if (!v->jpg_codec)
		return -ENODEV;
	if (!pd10_jpeg_hw_tbl_aligned((u64)tbl_dma))
		return -EINVAL;
	file_pa = lower_32_bits(src_dma);
	fsz_reg = pd10_jpeg_hw_file_size_reg(src_size + 16U);
	if (!fsz_reg)
		return -EINVAL;
	ret = pd10_jpeg_header_parse(src_cpu, src_size, &g);
	if (ret)
		return ret;
	ret = pd10_jpeg_hw_samp_ctrl(g.format, &samp, &ctrl);
	if (ret)
		return ret;

	pd10_jpg_dec_hw_reset(v->jpg_codec);
	writel(1U, v->jpg_codec + PD10_JPG_DEC_RANGE_EN);
	writel(0U, v->jpg_codec + PD10_JPG_DEC_IDCT_START);
	writel(0U, v->jpg_codec + PD10_JPG_DEC_IDCT_END);
	writel(0U, v->jpg_codec + PD10_JPG_DEC_IDCT_NUM);
	writel(0xffffffffU, v->jpg_codec + PD10_JPG_DEC_IDCT_SKIP1);
	writel(0xffffffffU, v->jpg_codec + PD10_JPG_DEC_IDCT_SKIP2);
	writel(file_pa & ~3U, v->jpg_codec + PD10_JPG_DEC_FILE_ADDR);
	writel((1U << (file_pa & 3U)) >> 1, v->jpg_codec + PD10_JPG_DEC_BYTE_OFF);
	writel(fsz_reg, v->jpg_codec + PD10_JPG_DEC_FILE_SIZE);
	writel(lower_32_bits(tbl_dma), v->jpg_codec + PD10_JPG_DEC_TBLS_ADDR);
	writel(samp, v->jpg_codec + PD10_JPG_DEC_SAMP_FAC);
	writel(ctrl, v->jpg_codec + PD10_JPG_DEC_CTRL);

	comp_id = ((u32)g.comp_id[0] << 24) | ((u32)g.comp_id[1] << 16) | ((u32)g.comp_id[2] << 8);
	qt_id = ((u32)g.q_id[0] << 8) | ((u32)g.q_id[1] << 4) | (u32)g.q_id[2];
	writel(comp_id, v->jpg_codec + PD10_JPG_DEC_COMP_ID);
	writel(qt_id, v->jpg_codec + PD10_JPG_DEC_QT_ID);
	writel(g.total_mcu > 0U ? g.total_mcu - 1U : 0U, v->jpg_codec + PD10_JPG_DEC_TOTAL_MCU);
	writel(g.mcu_per_row, v->jpg_codec + PD10_JPG_DEC_MCU_ROW);
	pd10_jpg_dec_write_du_regs(v->jpg_codec, &g);

	WRITE_ONCE(sl->last_status, 0U);
	seq = atomic_read(&sl->irq_seq);
	dma_wmb();
	writel(1U, v->jpg_codec + PD10_JPG_DEC_TRIG);
	(void)readl(v->jpg_codec + PD10_JPG_DEC_TRIG);

	rem = wait_event_interruptible_timeout(
		sl->wq, atomic_read(&sl->irq_seq) != seq,
		msecs_to_jiffies(timeout_ms));

	if (int_sta_out) {
		u32 latched = READ_ONCE(sl->last_status);
		*int_sta_out = latched ? latched : readl(v->jpg_codec + PD10_JPG_DEC_INT_STA);
	}
	if (hw_sta_out)
		*hw_sta_out = readl(v->jpg_codec + PD10_JPG_DEC_STATUS);
	if (mcu_cnt_out)
		*mcu_cnt_out = readl(v->jpg_codec + PD10_JPG_DEC_MCU_CNT);
	if (file_brp_out)
		*file_brp_out = readl(v->jpg_codec + PD10_JPG_DEC_FILE_BRP);
	if (timed_out_out)
		*timed_out_out = (rem == 0);

	/* Always return JPG_CODEC to clean idle so LARB0 is never left stalled. */
	pd10_jpg_dec_hw_reset(v->jpg_codec);
	return (rem < 0) ? -ERESTARTSYS : 0;
}

static bool pd10_vcodec_selftest_m4u_pt(struct device *dev)
{
	const size_t pt_bytes = PD10_M4U_DEFAULT_ENTRIES * sizeof(u32);
	u32 *pt_cpu;
	void *buf_cpu;
	dma_addr_t pt_dma = 0, buf_dma = 0;
	bool ok = false;

	pt_cpu = dma_alloc_coherent(dev, pt_bytes, &pt_dma, GFP_KERNEL);
	buf_cpu = dma_alloc_coherent(dev, PD10_M4U_PAGE_SIZE, &buf_dma, GFP_KERNEL);
	if (pt_cpu && buf_cpu &&
	    pd10_m4u_pt_aligned((u64)pt_dma) &&
	    pd10_m4u_pt_aligned((u64)buf_dma)) {
		memset(pt_cpu, 0, pt_bytes);
		if (pd10_m4u_map_pages(pt_cpu, PD10_M4U_DEFAULT_APERTURE,
				       PD10_M4U_PAGE_SIZE, (u64)buf_dma,
				       PD10_M4U_PAGE_SIZE, 0x002U) == 0 &&
		    pt_cpu[1] == ((u32)buf_dma | 0x002U) &&
		    pd10_m4u_unmap_pages(pt_cpu, PD10_M4U_DEFAULT_APERTURE,
					 PD10_M4U_PAGE_SIZE, PD10_M4U_PAGE_SIZE) == 0 &&
		    pt_cpu[1] == 0U)
			ok = true;
	}
	if (buf_cpu)
		dma_free_coherent(dev, PD10_M4U_PAGE_SIZE, buf_cpu, buf_dma);
	if (pt_cpu)
		dma_free_coherent(dev, pt_bytes, pt_cpu, pt_dma);
	return ok;
}

static size_t pd10_jpeg_find_sos_data(const u8 *buf, size_t len)
{
	size_t pos = 2;

	while (pos + 4 <= len) {
		u8 m;
		u16 slen;

		if (buf[pos] != 0xffU)
			return 0;
		while (pos < len && buf[pos] == 0xffU)
			pos++;
		if (pos + 2 > len)
			return 0;
		m = buf[pos++];
		if (m == 0xd9U)
			return 0;
		slen = ((u16)buf[pos] << 8) | buf[pos + 1];
		if (slen < 2 || pos + slen > len)
			return 0;
		if (m == 0xdaU)
			return pos + slen;
		pos += slen;
	}
	return 0;
}

static bool pd10_jpg_mtx_run_one(struct pd10_vcodec_drv *v, const char *name,
				 const u8 *src_cpu, dma_addr_t src_dma, u32 src_size,
				 u8 *tbl_cpu, dma_addr_t tbl_dma,
				 u32 file_off, u32 range_mode)
{
	struct pd10_vcodec_slot *sl = &v->slots[PD10_VCODEC_SLOT_JPEG];
	struct pd10_jpeg_geom g;
	u32 samp = 0, ctrl = 0, fsz_reg, comp_id, qt_id;
	u32 file_pa, file_rb, tbl_rb, ctrl_rb, int_sta = 0, hw_sta, mcu, brp, larb0_s = 0;
	u32 before_hits, irqs = 0, nz = 0, i;
	bool tmo = true, ok = false;
	int seq;

	if (pd10_jpeg_header_parse(src_cpu, src_size, &g) != 0 ||
	    pd10_jpeg_hw_samp_ctrl(g.format, &samp, &ctrl) != 0)
		return false;
	if (file_off >= src_size)
		return false;
	file_pa = lower_32_bits(src_dma) + file_off;
	fsz_reg = pd10_jpeg_hw_file_size_reg((src_size - file_off) + 16U);
	if (!fsz_reg)
		return false;

	memset(tbl_cpu, 0, PD10_JPG_DEC_TBL_MIN_SZ);
	pd10_jpg_dec_hw_reset(v->jpg_codec);
	if (range_mode == 1U) {
		/* Row 1..1 is past row 0 (16x16 image): decode bitstream without BRZ/MDP output. */
		writel(1U, v->jpg_codec + PD10_JPG_DEC_RANGE_EN);
		writel(1U, v->jpg_codec + PD10_JPG_DEC_IDCT_START);
		writel(1U, v->jpg_codec + PD10_JPG_DEC_IDCT_END);
		writel(0U, v->jpg_codec + PD10_JPG_DEC_IDCT_NUM);
	} else if (range_mode == 2U) {
		/* Row 0..0 with all IDCT MCU skip bits set. */
		writel(1U, v->jpg_codec + PD10_JPG_DEC_RANGE_EN);
		writel(0U, v->jpg_codec + PD10_JPG_DEC_IDCT_START);
		writel(0U, v->jpg_codec + PD10_JPG_DEC_IDCT_END);
		writel(0U, v->jpg_codec + PD10_JPG_DEC_IDCT_NUM);
		writel(0xffffffffU, v->jpg_codec + PD10_JPG_DEC_IDCT_SKIP1);
		writel(0xffffffffU, v->jpg_codec + PD10_JPG_DEC_IDCT_SKIP2);
	} else {
		writel(0U, v->jpg_codec + PD10_JPG_DEC_RANGE_EN);
	}
	writel(file_pa & ~3U, v->jpg_codec + PD10_JPG_DEC_FILE_ADDR);
	writel((1U << (file_pa & 3U)) >> 1, v->jpg_codec + PD10_JPG_DEC_BYTE_OFF);
	writel(fsz_reg, v->jpg_codec + PD10_JPG_DEC_FILE_SIZE);
	writel(lower_32_bits(tbl_dma), v->jpg_codec + PD10_JPG_DEC_TBLS_ADDR);
	writel(samp, v->jpg_codec + PD10_JPG_DEC_SAMP_FAC);
	writel(ctrl, v->jpg_codec + PD10_JPG_DEC_CTRL);

	comp_id = ((u32)g.comp_id[0] << 24) | ((u32)g.comp_id[1] << 16) | ((u32)g.comp_id[2] << 8);
	qt_id = ((u32)g.q_id[0] << 8) | ((u32)g.q_id[1] << 4) | (u32)g.q_id[2];
	writel(comp_id, v->jpg_codec + PD10_JPG_DEC_COMP_ID);
	writel(qt_id, v->jpg_codec + PD10_JPG_DEC_QT_ID);
	writel(g.total_mcu > 0U ? g.total_mcu - 1U : 0U, v->jpg_codec + PD10_JPG_DEC_TOTAL_MCU);
	writel(g.mcu_per_row, v->jpg_codec + PD10_JPG_DEC_MCU_ROW);
	pd10_jpg_dec_write_du_regs(v->jpg_codec, &g);

	file_rb = readl(v->jpg_codec + PD10_JPG_DEC_FILE_ADDR);
	tbl_rb = readl(v->jpg_codec + PD10_JPG_DEC_TBLS_ADDR);
	ctrl_rb = readl(v->jpg_codec + PD10_JPG_DEC_CTRL);

	before_hits = (u32)atomic_read(&sl->irq_hits);
	WRITE_ONCE(sl->last_status, 0U);
	seq = atomic_read(&sl->irq_seq);
	if (sl->irq_registered) {
		WRITE_ONCE(sl->in_selftest, true);
		enable_irq(sl->irq);
	}
	dma_wmb();
	writel(1U, v->jpg_codec + PD10_JPG_DEC_TRIG);
	(void)readl(v->jpg_codec + PD10_JPG_DEC_TRIG);

	if (sl->irq_registered) {
		long rem = wait_event_interruptible_timeout(
			sl->wq, atomic_read(&sl->irq_seq) != seq,
			msecs_to_jiffies(50U));
		u32 latched = READ_ONCE(sl->last_status);
		int_sta = latched ? latched : readl(v->jpg_codec + PD10_JPG_DEC_INT_STA);
		tmo = (rem == 0);
		disable_irq(sl->irq);
		WRITE_ONCE(sl->in_selftest, false);
		irqs = (u32)atomic_read(&sl->irq_hits) - before_hits;
	}

	hw_sta = readl(v->jpg_codec + PD10_JPG_DEC_STATUS);
	mcu = readl(v->jpg_codec + PD10_JPG_DEC_MCU_CNT);
	brp = readl(v->jpg_codec + PD10_JPG_DEC_FILE_BRP);
	if (v->larb0)
		larb0_s = readl(v->larb0 + PD10_LARB_STAT);
	dma_rmb();
	for (i = 0; i < PD10_JPG_DEC_TBL_ALIGN; i++) {
		if (tbl_cpu[i] != 0U)
			nz++;
	}
	ok = (!tmo && (int_sta & (PD10_JPG_DEC_INT_EOF | PD10_JPG_DEC_INT_RANGE)) != 0U);
	if (strcmp(name, "V1_SOI_DU") == 0 || ok) {
		v->jpg_st_int = int_sta;
		v->jpg_st_hw = hw_sta;
		v->jpg_st_mcu = mcu;
		v->jpg_st_brp = brp;
		v->jpg_st_irqs = irqs;
		v->jpg_st_tbl_nz = nz;
		v->jpg_st_timeout = tmo;
	}
	dev_info(v->dev,
		 "VCODEC_JPG_MTX NAME=%s OK=%u FILE=%08x/%08x TBL=%08x/%08x CTRL=%08x INT=%08x STA=%08x MCU=%u BRP=%08x LARB0=%08x IRQS=%u NZ=%u TMO=%u\n",
		 name, ok, file_pa, file_rb, lower_32_bits(tbl_dma), tbl_rb, ctrl_rb,
		 int_sta, hw_sta, mcu, brp, larb0_s, irqs, nz, tmo);

	pd10_jpg_dec_hw_reset(v->jpg_codec);
	return ok;
}

static void pd10_mdp_reset(void __iomem *base, bool is_rgbrot)
{
	u32 tries;

	if (!base)
		return;
	/* Stock libmhalmdp.so HardReset (0x1408c/0x12470: +0x38=1->0 flushes desc FIFO)
	 * followed by WarmReset (0x14168/0x12548: +0x38=2, poll !=2, +0x368 errata on RGBROT0/1). */
	writel(0U, base + 0x30U);
	writel(0U, base + 0x28U);
	writel(1U, base + 0x38U);
	udelay(2U);
	writel(0U, base + 0x38U);
	writel(2U, base + 0x38U);
	for (tries = 0U; tries < 2000U; tries++) {
		if (readl(base + 0x38U) != 2U)
			break;
		udelay(1U);
	}
	if (is_rgbrot) {
		writel(0x08000003U, base + 0x368U);
		writel(2U, base + 0x38U);
		writel(2U, base + 0x38U);
		writel(2U, base + 0x38U);
		writel(2U, base + 0x38U);
		writel(2U, base + 0x38U);
		writel(0x08000007U, base + 0x368U);
		writel(2U, base + 0x38U);
		for (tries = 0U; tries < 2000U; tries++) {
			if (readl(base + 0x38U) != 2U)
				break;
			udelay(1U);
		}
	}
}

static bool pd10_mdp_queue_push(void __iomem *base, u32 val)
{
	u32 tries;

	for (tries = 0U; tries < 2000U; tries++) {
		if ((readl(base + 0x58U) & 1U) != 0U) {
			writel(val, base + 0x70U);
			return true;
		}
		udelay(1U);
	}
	return false;
}

static bool pd10_mdp_rotdma_start(void __iomem *rot, dma_addr_t dst_dma,
				  u32 rot_cfg, u32 q78, bool direct_mode,
				  u32 out_w, u32 out_h)
{
	bool qok = true;
	u32 dst_stride = out_w * 2U;

	/* Stock libmhalmdp.so ROTDMA_I::_Config (0x16dfc..0x17318):
	 * +0x200=0 selects mem2mem mode (non-zero is HW-trigger mode). */
	pd10_mdp_reset(rot, true);
	writel(0x00330000U, rot + 0x00U);       /* IRQ_FLAG_CLR */
	writel(0x00000033U, rot + 0x08U);       /* IRQ_EN */
	writel(0x00008000U, rot + 0x18U);       /* CFG init */
	if (!direct_mode)
		writel(rot_cfg, rot + 0x18U);   /* CFG DESC_MODE */
	writel(0U, rot + 0x20U);
	writel(q78, rot + 0x78U);
	writel(0U, rot + 0x200U);
	writel(0U, rot + 0x300U);
	writel(0xc2004000U, rot + 0x308U);      /* ROT SYSRAM Y start */
	writel(0xc2004000U, rot + 0x310U);      /* ROT SYSRAM Y cur */
	writel(0xc2004200U, rot + 0x380U);      /* ROT SYSRAM UV start */
	writel(0xc2004200U, rot + 0x388U);      /* ROT SYSRAM UV cur */
	writel(lower_32_bits(dst_dma), rot + 0x318U); /* Y_DST_STR_ADDR */
	writel(0U, rot + 0x320U);
	writel(0U, rot + 0x328U);
	writel((out_h << 16) | out_w, rot + 0x330U);  /* SRC_W_H */
	writel((out_h << 16) | out_w, rot + 0x338U);  /* CLIP_W_H */
	writel(0U, rot + 0x340U);                     /* CLIP_OFS */
	writel(dst_stride, rot + 0x348U);             /* DST_W_IN_BYTE */
	writel(dst_stride, rot + 0x350U);             /* CLIP_W_IN_BYTE */
	writel(out_h * 2U, rot + 0x358U);             /* CLIP_H_IN_BYTE */
	writel(0x80000032U, rot + 0x368U);            /* CON (RGB565=2 + bit31) */
	writel(0x0110200fU, rot + 0x36cU);            /* FIFO_CFG */
	writel(0x00020011U, rot + 0x370U);            /* Y FIFO */
	writel(0x00020011U, rot + 0x374U);            /* UV FIFO */
	writel(0U, rot + 0x378U);                     /* dither off */
	if (!direct_mode)
		qok = pd10_mdp_queue_push(rot, lower_32_bits(dst_dma));
	writel(1U, rot + 0x30U);                      /* EN=1 */
	return qok;
}

static bool pd10_mdp_rdma0_start(void __iomem *rdma0, dma_addr_t src_dma,
				 dma_addr_t u_dma, dma_addr_t v_dma, u32 src_stride,
				 u32 cfg_val, u32 nwords, u32 con_val,
				 u32 sysram_base, u32 q78, bool set_fifo, u32 rq_trace[4])
{
	bool qok = true;
	u32 w;

	/* Stock libmhalmdp.so RDMA_I::_Config (0x17c1e..0x17ca0). */
	pd10_mdp_reset(rdma0, false);
	writel((16U << 16) | 16U, rdma0 + 0x34cU);    /* SRC_W_H */
	writel(src_stride, rdma0 + 0x354U);           /* SRC_W_IN_BYTE */
	writel((16U << 16) | 16U, rdma0 + 0x358U);    /* CLIP_W_H */
	writel(src_stride, rdma0 + 0x35cU);           /* CLIP_W_IN_BYTE */
	writel(con_val, rdma0 + 0x360U);              /* CON (RGB565 or I420) */
	if (set_fifo) {
		writel(0x0110200fU, rdma0 + 0x36cU);  /* FIFO_CFG */
		writel(0x00020011U, rdma0 + 0x370U);  /* Y FIFO */
	} else {
		writel(0U, rdma0 + 0x370U);
	}
	if (sysram_base != 0U) {
		writel(sysram_base, rdma0 + 0x384U);  /* RDMA0 SYSRAM base */
		writel(0x00001000U, rdma0 + 0x388U);  /* RDMA0 SYSRAM size */
	}
	writel(0x00230000U, rdma0 + 0x00U);           /* IRQ_FLAG_CLR */
	writel(0x00000023U, rdma0 + 0x08U);           /* IRQ_EN */
	writel(0U, rdma0 + 0x18U);                    /* CFG init */
	if (cfg_val != 0U)
		writel(cfg_val, rdma0 + 0x18U);       /* CFG DESC_MODE */
	writel(0U, rdma0 + 0x20U);
	writel(0U, rdma0 + 0x28U);
	writel(q78, rdma0 + 0x78U);
	writel(lower_32_bits(src_dma), rdma0 + 0x340U); /* Y / RGB565 src PA */
	writel(lower_32_bits(u_dma), rdma0 + 0x344U);   /* U src PA */
	writel(lower_32_bits(v_dma), rdma0 + 0x348U);   /* V src PA */
	rq_trace[0] = readl(rdma0 + 0x58U);
	rq_trace[1] = rq_trace[2] = rq_trace[3] = 0xffffffffU;
	for (w = 0U; w < nwords && w < 3U; w++) {
		u32 val = (w == 0U) ? lower_32_bits(src_dma) : 0U;

		if (qok)
			qok = pd10_mdp_queue_push(rdma0, val);
		rq_trace[w + 1U] = readl(rdma0 + 0x58U);
	}
	writel(1U, rdma0 + 0x30U);                    /* EN=1 */
	return qok;
}

static void pd10_vcodec_selftest_mdp_brz(struct pd10_vcodec_drv *v,
					 u8 *src_cpu, dma_addr_t src_dma,
					 u8 *tbl_cpu, dma_addr_t tbl_dma)
{
	static const struct {
		const char *name;
		u8 flags;      /* bit0=is_jpg, bit1=rot_dir, bit2=prz_1to1, bit4=use_crz_r1, bit5=set_fifo, bit6=use_vrot0 */
		u32 p0;        /* RDMA0_MOUT_SEL (mm1+0x138) */
		u32 m190;      /* RDMA0_MOUT_SEL2 (mm1+0x190) */
		u32 p1;        /* PRZ0_ISEL or CRZ_ISEL */
		u32 con;       /* RDMA0 CON (+0x360) */
		u32 rcfg;      /* RDMA0 CFG (+0x18) */
		u32 rnwords;   /* RDMA0 queue words */
		u32 sbase;     /* RDMA0 SYSRAM base (+0x384) */
		u32 rot_cfg;   /* ROTDMA CFG (+0x18) */
		u32 q78;       /* +0x78 value */
		u32 prz_mout;  /* PRZ0_MOUT_SEL (mm1+0x168) */
		u32 out_sz;    /* output W=H (16 or 32) */
		u8  src_mode;  /* 0=RGB565 magenta, 1=I420 white, 2=I420 red */
	} cases[] = {
		{ "M18_RGB565_PRZBYP",  0x02U, 0x04U, 0x00U, 0U, 0x8000f082U, 0x00000000U, 0U, 0x00000000U, 0x00008000U, 0U, 0x02U, 16U, 0U },
		{ "M18_RGB565_PRZ_CFG", 0x06U, 0x04U, 0x00U, 0U, 0x8000f082U, 0x00000000U, 0U, 0x00000000U, 0x00008000U, 0U, 0x02U, 16U, 0U },
		{ "M18_RGB565_SCALE2X", 0x06U, 0x04U, 0x00U, 0U, 0x8000f082U, 0x00000000U, 0U, 0x00000000U, 0x00008000U, 0U, 0x02U, 32U, 0U },
		{ "M18_I420_WHITE",     0x06U, 0x04U, 0x00U, 0U, 0x8a69f085U, 0x00000000U, 0U, 0x00000000U, 0x00008000U, 0U, 0x02U, 16U, 1U },
		{ "M18_I420_RED",       0x06U, 0x04U, 0x00U, 0U, 0x8a69f085U, 0x00000000U, 0U, 0x00000000U, 0x00008000U, 0U, 0x02U, 16U, 2U },
	};
	const u32 cg0_mask = BIT(7); /* MM10_SMI_LARB1_EMI */
	const u32 cg1_mask = BIT(12) | BIT(15) | BIT(25) | BIT(26); /* RGB_ROT0 | VDO_ROT0 | BRZ_MOUT | BRZ */
	const u32 cg2_mask = BIT(7); /* MM12_SMI_LARB1 */
	void __iomem *mm1 = NULL, *larb1 = NULL, *brz = NULL, *crz = NULL;
	void __iomem *ipp = NULL, *vrz0 = NULL, *prz0 = NULL, *rot0 = NULL, *rot1 = NULL;
	void __iomem *rdma0 = NULL, *vrot0 = NULL, *sysram = NULL;
	u8 *dst_cpu = NULL, *rdma_src_cpu = NULL;
	dma_addr_t dst_dma = 0, rdma_src_dma = 0;
	u32 cg0_before = 0, cg0_after = 0;
	u32 cg1_before = 0, cg1_after = 0;
	u32 cg2_before = 0, cg2_after = 0;
	u32 mout_100 = 0, mout_104 = 0, mout_10c = 0, mout_114 = 0, mout_118 = 0;
	u32 mout_128 = 0, rdma0_mout_en = 0, mout_138 = 0, mout_150 = 0, mout_158 = 0, mout_15c = 0, rdma0_con_190 = 0;
	u32 ipp_mout_en = 0, ipp_mout_sel = 0, ipp_mout_con = 0;
	u32 prz0_mout_en = 0, prz0_mout_sel = 0, prz0_mout_con = 0;
	u32 brz_mout_en = 0, brz_mout_sel = 0;
	u32 brz0, brz4, brz8, brzc, rot0_0, rot0_4, rot0_10, rot0_18;
	u32 rdma0_0 = 0, rdma0_10 = 0, vrot0_0 = 0, vrot0_10 = 0;
	u32 l1_stat = 0, l1_con = 0;
	u32 c, i;
	bool clk_ok;

	mm1 = ioremap(PD10_MMSYS1_CFG_BASE, 0x1000U);
	larb1 = ioremap(PD10_SMI_LARB1_BASE, 0x1000U);
	brz = ioremap(PD10_BRZ_BASE, 0x1000U);
	crz = ioremap(PD10_CRZ_BASE, 0x1000U);
	ipp = ioremap(PD10_IPP_BASE, 0x1000U);
	vrz0 = ioremap(PD10_VRZ0_BASE, 0x1000U);
	prz0 = ioremap(PD10_PRZ0_BASE, 0x1000U);
	rot0 = ioremap(PD10_RGB_ROT0_BASE, 0x1000U);
	rot1 = ioremap(PD10_RGB_ROT1_BASE, 0x1000U);
	rdma0 = ioremap(PD10_RDMA0_BASE, 0x1000U);
	vrot0 = ioremap(PD10_VDO_ROT0_BASE, 0x1000U);
	/* Lower 32 KiB MDP SYSRAM only (0xc2000000..0xc2007fff, 192 KiB below AUDIO_SRAM_PA=0xc2038000). */
	sysram = ioremap(0xc2000000U, 0x8000U);
	dst_cpu = dma_alloc_coherent(v->dev, PD10_M4U_PAGE_SIZE, &dst_dma, GFP_KERNEL);
	rdma_src_cpu = dma_alloc_coherent(v->dev, PD10_M4U_PAGE_SIZE, &rdma_src_dma, GFP_KERNEL);
	if (!mm1 || !larb1 || !brz || !crz || !ipp || !vrz0 || !prz0 || !rot0 || !rot1 || !dst_cpu) {
		dev_info(v->dev, "VCODEC_MDP_MTX NAME=M1_CLK_ID OK=0 MAP=%u/%u/%u/%u/%u/%u/%u/%u/%u DST=%u\n",
			 !!mm1, !!larb1, !!brz, !!crz, !!ipp, !!vrz0, !!prz0, !!rot0, !!rot1, !!dst_cpu);
		goto out;
	}

	/* MMSYS1_CG_CON0/1/2 (+0x00/+0x04/+0x08), CG_SET (+0x10/+0x14/+0x18), CG_CLR (+0x20/+0x24/+0x28). */
	cg0_before = readl(mm1 + 0x00U);
	cg1_before = readl(mm1 + 0x04U);
	cg2_before = readl(mm1 + 0x08U);
	writel(cg0_mask, mm1 + 0x20U);
	writel(cg1_mask, mm1 + 0x24U);
	writel(cg2_mask, mm1 + 0x28U);
	cg0_after = readl(mm1 + 0x00U);
	cg1_after = readl(mm1 + 0x04U);
	cg2_after = readl(mm1 + 0x08U);
	clk_ok = ((cg0_after & cg0_mask) == 0U) &&
		 ((cg1_after & cg1_mask) == 0U) &&
		 ((cg2_after & cg2_mask) == 0U);

	l1_stat = readl(larb1 + PD10_LARB_STAT);
	l1_con = readl(larb1 + PD10_LARB_CON);
	brz0 = readl(brz + 0x00U);
	brz4 = readl(brz + 0x04U);
	brz8 = readl(brz + 0x08U);
	brzc = readl(brz + 0x0cU);
	rot0_0 = readl(rot0 + 0x00U);
	rot0_4 = readl(rot0 + 0x28U);  /* stock ROTDMA_I STOP */
	rot0_10 = readl(rot0 + 0x30U); /* stock ROTDMA_I EN */
	rot0_18 = readl(rot0 + 0x38U); /* stock ROTDMA_I RESET */
	if (rdma0) {
		rdma0_0 = readl(rdma0 + 0x00U);
		rdma0_10 = readl(rdma0 + 0x30U); /* stock RDMA_I EN */
	}
	if (vrot0) {
		vrot0_0 = readl(vrot0 + 0x00U);
		vrot0_10 = readl(vrot0 + 0x30U); /* stock ROTDMA_I EN */
	}
	dev_info(v->dev,
		 "VCODEC_MDP_MTX NAME=M1_CLK_ID OK=%u CG0=%08x->%08x CG1=%08x->%08x CG2=%08x->%08x LARB1=%08x/%08x BRZ=%08x/%08x/%08x/%08x ROT0=%08x/%08x/%08x/%08x RDMA0=%08x/%08x VROT0=%08x/%08x\n",
		 clk_ok, cg0_before, cg0_after, cg1_before, cg1_after, cg2_before, cg2_after,
		 l1_stat, l1_con, brz0, brz4, brz8, brzc, rot0_0, rot0_4, rot0_10, rot0_18,
		 rdma0_0, rdma0_10, vrot0_0, vrot0_10);

	if (sysram) {
		u32 o0 = readl(sysram + 0x0000U), o4 = readl(sysram + 0x4000U);
		u32 b1, b2, r1, r2;

		writel(0x5a5aa5a5U, sysram + 0x0000U);
		b1 = readl(sysram + 0x0000U);
		writel(0xa5a55a5aU, sysram + 0x0000U);
		b2 = readl(sysram + 0x0000U);
		writel(0x5a5aa5a5U, sysram + 0x4000U);
		r1 = readl(sysram + 0x4000U);
		writel(0xa5a55a5aU, sysram + 0x4000U);
		r2 = readl(sysram + 0x4000U);
		writel(o0, sysram + 0x0000U);
		writel(o4, sysram + 0x4000U);
		dev_info(v->dev,
			 "VCODEC_MDP_MTX NAME=M4_SYSRAM_RW OK=%u BRZ0=%08x/%08x ROT0=%08x/%08x\n",
			 (b1 == 0x5a5aa5a5U && b2 == 0xa5a55a5aU &&
			  r1 == 0x5a5aa5a5U && r2 == 0xa5a55a5aU),
			 b1, b2, r1, r2);
	}
	dev_info(v->dev,
		 "VCODEC_MDP_MTX NAME=M12_LARB1_DUMP OK=1 L1_200=%08x/%08x L1_380=%08x L1_A00=%08x/%08x RDMA_RB=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x\n",
		 readl(larb1 + 0x200U), readl(larb1 + 0x204U), readl(larb1 + 0x380U),
		 readl(larb1 + 0xa00U), readl(larb1 + 0xa04U),
		 rdma0 ? readl(rdma0 + 0x18U) : 0U, rdma0 ? readl(rdma0 + 0x340U) : 0U,
		 rdma0 ? readl(rdma0 + 0x360U) : 0U, rdma0 ? readl(rdma0 + 0x384U) : 0U,
		 rdma0 ? readl(rdma0 + 0x388U) : 0U, rdma0 ? readl(rdma0 + 0x3c0U) : 0U,
		 rdma0 ? readl(rdma0 + 0x3c4U) : 0U, rdma0 ? readl(rdma0 + 0x3c8U) : 0U);

	/* Save prior MMSYS1 mux/MOUT state before independent M4 matrix. */
	mout_100 = readl(mm1 + 0x100U);
	mout_104 = readl(mm1 + 0x104U);
	mout_10c = readl(mm1 + 0x10cU);
	mout_114 = readl(mm1 + 0x114U);
	mout_118 = readl(mm1 + 0x118U);
	mout_128 = readl(mm1 + 0x128U);
	rdma0_mout_en = readl(mm1 + 0x130U);
	mout_138 = readl(mm1 + 0x138U);
	ipp_mout_en = readl(mm1 + 0x140U);
	ipp_mout_sel = readl(mm1 + 0x148U);
	ipp_mout_con = readl(mm1 + 0x14cU);
	mout_150 = readl(mm1 + 0x150U);
	mout_158 = readl(mm1 + 0x158U);
	mout_15c = readl(mm1 + 0x15cU);
	prz0_mout_en = readl(mm1 + 0x160U);
	prz0_mout_sel = readl(mm1 + 0x168U);
	prz0_mout_con = readl(mm1 + 0x16cU);
	rdma0_con_190 = readl(mm1 + 0x190U);
	brz_mout_en = readl(mm1 + 0x220U);
	brz_mout_sel = readl(mm1 + 0x228U);

	if (rdma_src_cpu) {
		memset(rdma_src_cpu, 0, PD10_M4U_PAGE_SIZE);
		for (i = 0U; i < 512U; i += 2U) {
			rdma_src_cpu[i] = 0x1fU;
			rdma_src_cpu[i + 1U] = 0xf8U; /* RGB565 magenta 0xf81f */
		}
		dma_wmb();
	}

	for (c = 0U; c < ARRAY_SIZE(cases); c++) {
		bool is_rdma = ((cases[c].flags & 0x01U) == 0U);
		bool rot_dir = ((cases[c].flags & 0x02U) != 0U);
		bool prz_1to1 = ((cases[c].flags & 0x04U) != 0U);
		bool use_crz_r1 = ((cases[c].flags & 0x10U) != 0U);
		bool set_fifo = ((cases[c].flags & 0x20U) != 0U);
		bool use_vrot0 = ((cases[c].flags & 0x40U) != 0U);
		u32 rq_tr[4] = { 0U, 0U, 0U, 0U };
		void __iomem *active_rot = use_vrot0 ? vrot0 : (use_crz_r1 ? rot1 : rot0);
		u32 pix_nz = 0U, pix_crc = 0U, brz_wr = 0U, rot_wr = 0U, sys_wr = 0U;
		u32 bw0 = 0U, bw1 = 0U, rdw0 = 0U, rdw1 = 0U;
		bool ok_dec = false, q_rot = false, q_rdma = false;

		if ((is_rdma && (!rdma0 || !rdma_src_cpu)) || !active_rot)
			continue;

		/* Clean baseline reset of all MDP stages before each independent test. */
		memset(dst_cpu, 0, PD10_M4U_PAGE_SIZE);
		if (sysram) {
			for (i = 0U; i < (0x8000U / 4U); i++)
				writel(0xdeadbeefU, sysram + (i * 4U));
		}
		writel(0U, brz + 0x00U);
		writel(0x00010000U, brz + 0x00U);
		writel(0U, brz + 0x00U);
		writel(0U, mm1 + 0x220U);
		writel(1U, mm1 + 0x224U);
		writel(0U, mm1 + 0x224U);
		writel(0U, mm1 + 0x130U);
		writel(1U, mm1 + 0x134U);
		writel(0U, mm1 + 0x134U);
		writel(0x00010000U, crz + 0x04U);
		writel(0U, crz + 0x04U);
		writel(0U, mm1 + 0x140U);
		writel(1U, mm1 + 0x144U);
		writel(0U, mm1 + 0x144U);
		writel(0U, mm1 + 0x150U);
		writel(1U, mm1 + 0x154U);
		writel(0U, mm1 + 0x154U);
		writel(0U, ipp + 0x320U);
		writel(0x00010000U, vrz0 + 0x04U);
		writel(0U, vrz0 + 0x04U);
		writel(0U, mm1 + 0x160U);
		writel(1U, mm1 + 0x164U);
		writel(0U, mm1 + 0x164U);
		writel(0x00010000U, prz0 + 0x04U);
		writel(0U, prz0 + 0x04U);
		pd10_mdp_reset(rdma0, false);
		pd10_mdp_reset(rot0, true);
		pd10_mdp_reset(rot1, true);
		pd10_mdp_reset(vrot0, true);

		/* 1. Source stage: single-bit MOUT_SEL + MOUT_CLR already pulsed above. */
		if (!is_rdma) {
			writel(0x3U, brz + 0x08U);
			writel(0x00000050U, brz + 0x10U);
			writel(0xc2000000U, brz + 0x14U);        /* BRZ SYSRAM Y (256 B) */
			writel(0xc2000100U, brz + 0x18U);        /* BRZ SYSRAM U (64 B) */
			writel(0xc2000140U, brz + 0x1cU);        /* BRZ SYSRAM V (64 B) */
			writel(16U, brz + 0x20U);                /* BRZ line count (16) */
			writel((16U << 16) | 16U, brz + 0x0cU);  /* BRZ src H<<16|W */
			writel(cases[c].p0, mm1 + 0x228U);       /* single-bit BRZ_MOUT_SEL */
			writel(1U, mm1 + 0x220U);                /* BRZ_MOUT_EN */
			writel(1U, brz + 0x00U);                 /* BRZ_EN */
		} else {
			writel(cases[c].p0, mm1 + 0x138U);       /* RDMA0_MOUT_SEL bits 0..2 */
			writel(cases[c].m190, mm1 + 0x190U);     /* RDMA0_MOUT_SEL bits 3..4 */
			writel(1U, mm1 + 0x130U);                /* RDMA0_MOUT_EN=1 */
			writel(0U, mm1 + 0x10cU);                /* MOUT_ISEL=R_DMA0_MOUT */
			writel(0x02U, mm1 + 0x158U);             /* MOUT_SEL=PRZ0_ISEL */
			writel(0U, mm1 + 0x15cU);                /* MOUT_CON=0 */
			writel(1U, mm1 + 0x150U);                /* MOUT_EN=1 */
		}

		/* 2. Intermediate path stage: CRZ->IPP->VRZ0->RGBROT1 or PRZ0->RGBROT0. */
		if (use_crz_r1) {
			writel(cases[c].p1, mm1 + 0x100U);       /* CRZ_ISEL */
			writel(0x00008000U, crz + 0x00U);        /* CRZ bypass */
			writel(0U, crz + 0x04U);
			writel(0U, ipp + 0x00U);
			writel(0U, ipp + 0x04U);
			writel(0x00001000U, ipp + 0x320U);       /* IPP bypass */
			writel(1U, mm1 + 0x104U);                /* IPP_ISEL=1 (CRZ) */
			writel(0x08U, mm1 + 0x148U);             /* IPP_MOUT_SEL=VRZ0 */
			writel(0U, mm1 + 0x14cU);
			writel(1U, mm1 + 0x140U);                /* IPP_MOUT_EN=1 */
			writel(2U, mm1 + 0x118U);                /* VRZ0_ISEL=2 (IPP) */
			writel(0x00008000U, vrz0 + 0x00U);       /* VRZ0 bypass */
			writel(0U, vrz0 + 0x04U);
		} else {
			writel(cases[c].p1, mm1 + 0x114U);       /* PRZ0_ISEL */
			writel(cases[c].prz_mout, mm1 + 0x168U); /* PRZ0_MOUT_SEL */
			writel(0U, mm1 + 0x16cU);
			if (prz_1to1) {
				u32 out_sz = cases[c].out_sz ? cases[c].out_sz : 16U;
				u32 ratio = (out_sz == 32U) ? 0x0007bdf8U : 0x00100000U;

				writel(0x01e00e40U, prz0 + 0x00U);
				writel((16U << 16) | 16U, prz0 + 0xf0U);
				writel((16U << 16) | 16U, prz0 + 0x10U);
				writel((out_sz << 16) | out_sz, prz0 + 0x14U);
				writel(0x0000000fU, prz0 + 0xf4U);
				writel(0x0000000fU, prz0 + 0xf8U);
				writel(ratio, prz0 + 0x18U);
				writel(ratio, prz0 + 0x1cU);
				writel(0x00000101U, prz0 + 0x40U);
				writel(1U, mm1 + 0x160U);
				writel(1U, prz0 + 0x04U);
			} else {
				writel(0x00008000U, prz0 + 0x00U);
				writel(0U, prz0 + 0x04U);
				writel(1U, mm1 + 0x160U);
			}
			writel(0U, mm1 + 0x128U);                /* RGBROT0_ISEL=0 */
		}

		/* 3. Prepare source pattern (RGB565 or I420), start ROTDMA then RDMA0. */
		if (is_rdma && rdma_src_cpu) {
			memset(rdma_src_cpu, 0, PD10_M4U_PAGE_SIZE);
			if (cases[c].src_mode == 0U) {
				for (i = 0U; i < 512U; i += 2U) {
					rdma_src_cpu[i] = 0x1fU;
					rdma_src_cpu[i + 1U] = 0xf8U;
				}
			} else if (cases[c].src_mode == 1U) {
				memset(rdma_src_cpu, 235, 256U);         /* Y=235 white */
				memset(rdma_src_cpu + 0x100U, 128, 64U); /* U=128 */
				memset(rdma_src_cpu + 0x140U, 128, 64U); /* V=128 */
			} else {
				memset(rdma_src_cpu, 81, 256U);          /* Y=81 red */
				memset(rdma_src_cpu + 0x100U, 90, 64U);  /* U=90 */
				memset(rdma_src_cpu + 0x140U, 240, 64U); /* V=240 */
			}
			dma_wmb();
		}
		q_rot = pd10_mdp_rotdma_start(active_rot, dst_dma, cases[c].rot_cfg,
					      cases[c].q78, rot_dir,
					      cases[c].out_sz ? cases[c].out_sz : 16U,
					      cases[c].out_sz ? cases[c].out_sz : 16U);
		if (!is_rdma) {
			ok_dec = pd10_jpg_mtx_run_one(v, cases[c].name, src_cpu, src_dma,
						      sizeof(pd10_jpeg_selftest_vec), tbl_cpu, tbl_dma,
						      0U, 0U);
			udelay(200U);
		} else {
			bool is_i420 = (cases[c].src_mode != 0U);

			q_rdma = pd10_mdp_rdma0_start(rdma0, rdma_src_dma,
						      is_i420 ? (rdma_src_dma + 0x100U) : 0U,
						      is_i420 ? (rdma_src_dma + 0x140U) : 0U,
						      is_i420 ? 16U : 32U,
						      cases[c].rcfg, cases[c].rnwords, cases[c].con,
						      cases[c].sbase, cases[c].q78, set_fifo, rq_tr);
			udelay(500U);
		}
		dma_rmb();
		for (i = 0U; i < 2048U; i++) {
			if (dst_cpu[i] != 0U)
				pix_nz++;
			if (i < 1024U)
				pix_crc = (pix_crc * 33U) ^ dst_cpu[i];
		}
		if (sysram) {
			bw0 = readl(sysram + 0x00U);
			bw1 = readl(sysram + 0x04U);
			rdw0 = readl(sysram + 0x1000U);
			rdw1 = readl(sysram + 0x1004U);
			for (i = 0U; i < 128U; i++) {
				if (readl(sysram + (i * 4U)) != 0xdeadbeefU)
					brz_wr++;
			}
			for (i = 0U; i < 256U; i++) {
				if (readl(sysram + 0x4000U + (i * 4U)) != 0xdeadbeefU)
					rot_wr++;
			}
			for (i = 0U; i < (0x8000U / 4U); i++) {
				if (readl(sysram + (i * 4U)) != 0xdeadbeefU)
					sys_wr++;
			}
		}
		if (!is_rdma) {
			dev_info(v->dev,
				 "VCODEC_MDP_MTX NAME=%s OK=%u DEC=%u PIX_NZ=%u PIX_CRC=%08x BRZ_WR=%u ROT_WR=%u Q=%u Q40=%08x/%08x QSTA=%08x/%08x IPOS=%08x PRZ0=%08x BRZ_W=%08x/%08x BRZ=%08x ROT=%08x/%08x/%08x LARB1=%08x\n",
				 cases[c].name, (ok_dec && pix_nz > 0U), ok_dec, pix_nz, pix_crc,
				 brz_wr, rot_wr, q_rot,
				 readl(active_rot + 0x40U), readl(active_rot + 0x48U),
				 readl(active_rot + 0x58U), readl(active_rot + 0x5cU),
				 readl(active_rot + 0x430U), readl(prz0 + 0x08U),
				 bw0, bw1, readl(brz + 0x04U),
				 readl(active_rot + 0x00U), readl(active_rot + 0x30U),
				 readl(active_rot + 0x68U), readl(larb1 + PD10_LARB_STAT));
		} else {
			u32 p0_val = (u32)dst_cpu[0] | ((u32)dst_cpu[1] << 8) |
				     ((u32)dst_cpu[2] << 16) | ((u32)dst_cpu[3] << 24);

			dev_info(v->dev,
				 "VCODEC_MDP_MTX NAME=%s OK=%u PIX_NZ=%u PIX_CRC=%08x P0=%08x R340=%08x ROT_WR=%u SYS_WR=%u Q=%u/%u RQ=%x/%x/%x/%x R40=%08x/%08x RD_W=%08x/%08x QSTA=%08x/%08x RPOS=%08x IPOS=%08x PRZ0=%08x RDMA0=%08x/%08x ROT=%08x/%08x/%08x REQ=%08x/%08x LARB1=%08x\n",
				 cases[c].name, (pix_nz > 0U), pix_nz, pix_crc, p0_val,
				 readl(rdma0 + 0x340U), rot_wr, sys_wr,
				 q_rdma, q_rot, rq_tr[0], rq_tr[1], rq_tr[2], rq_tr[3],
				 readl(rdma0 + 0x40U), readl(rdma0 + 0x58U), rdw0, rdw1,
				 readl(active_rot + 0x58U), readl(active_rot + 0x5cU),
				 readl(rdma0 + 0x3c8U), readl(active_rot + 0x430U),
				 readl(prz0 + 0x08U),
				 readl(rdma0 + 0x00U), readl(rdma0 + 0x30U),
				 readl(active_rot + 0x00U), readl(active_rot + 0x30U),
				 readl(active_rot + 0x68U),
				 readl(mm1 + 0x200U), readl(mm1 + 0x204U),
				 readl(larb1 + PD10_LARB_STAT));
		}
	}

	/* Restore clean idle state and prior MMSYS1 MOUT/SEL/CG bits. */
	writel(0U, brz + 0x00U);
	writel(0x00010000U, brz + 0x00U);
	writel(0U, brz + 0x00U);
	writel(1U, mm1 + 0x224U);
	writel(0U, mm1 + 0x224U);
	writel(0U, mm1 + 0x130U);
	writel(1U, mm1 + 0x134U);
	writel(0U, mm1 + 0x134U);
	writel(0x00010000U, crz + 0x04U);
	writel(0U, crz + 0x04U);
	writel(0U, mm1 + 0x140U);
	writel(1U, mm1 + 0x144U);
	writel(0U, mm1 + 0x144U);
	writel(0U, ipp + 0x320U);
	writel(0x00010000U, vrz0 + 0x04U);
	writel(0U, vrz0 + 0x04U);
	writel(0U, mm1 + 0x160U);
	writel(0x00010000U, prz0 + 0x04U);
	writel(0U, prz0 + 0x04U);
	writel(1U, mm1 + 0x164U);
	writel(0U, mm1 + 0x164U);
	writel(0U, mm1 + 0x150U);
	writel(1U, mm1 + 0x154U);
	writel(0U, mm1 + 0x154U);
	pd10_mdp_reset(rdma0, false);
	pd10_mdp_reset(rot0, true);
	pd10_mdp_reset(rot1, true);
	pd10_mdp_reset(vrot0, true);
	writel(mout_100, mm1 + 0x100U);
	writel(mout_104, mm1 + 0x104U);
	writel(mout_10c, mm1 + 0x10cU);
	writel(mout_114, mm1 + 0x114U);
	writel(mout_118, mm1 + 0x118U);
	writel(mout_128, mm1 + 0x128U);
	writel(mout_138, mm1 + 0x138U);
	writel(rdma0_con_190, mm1 + 0x190U);
	writel(rdma0_mout_en, mm1 + 0x130U);
	writel(ipp_mout_sel, mm1 + 0x148U);
	writel(ipp_mout_con, mm1 + 0x14cU);
	writel(ipp_mout_en, mm1 + 0x140U);
	writel(mout_150, mm1 + 0x150U);
	writel(mout_158, mm1 + 0x158U);
	writel(mout_15c, mm1 + 0x15cU);
	writel(prz0_mout_sel, mm1 + 0x168U);
	writel(prz0_mout_con, mm1 + 0x16cU);
	writel(prz0_mout_en, mm1 + 0x160U);
	writel(brz_mout_en, mm1 + 0x220U);
	writel(brz_mout_sel, mm1 + 0x228U);
	if (cg0_before & cg0_mask)
		writel(cg0_before & cg0_mask, mm1 + 0x10U);
	if (cg1_before & cg1_mask)
		writel(cg1_before & cg1_mask, mm1 + 0x14U);
	if (cg2_before & cg2_mask)
		writel(cg2_before & cg2_mask, mm1 + 0x18U);
out:
	if (rdma_src_cpu)
		dma_free_coherent(v->dev, PD10_M4U_PAGE_SIZE, rdma_src_cpu, rdma_src_dma);
	if (dst_cpu)
		dma_free_coherent(v->dev, PD10_M4U_PAGE_SIZE, dst_cpu, dst_dma);
	if (sysram)
		iounmap(sysram);
	if (vrot0)
		iounmap(vrot0);
	if (rdma0)
		iounmap(rdma0);
	if (rot1)
		iounmap(rot1);
	if (rot0)
		iounmap(rot0);
	if (prz0)
		iounmap(prz0);
	if (vrz0)
		iounmap(vrz0);
	if (ipp)
		iounmap(ipp);
	if (crz)
		iounmap(crz);
	if (brz)
		iounmap(brz);
	if (larb1)
		iounmap(larb1);
	if (mm1)
		iounmap(mm1);
}

static void pd10_vcodec_selftest_vdec_alive(struct pd10_vcodec_drv *v)
{
	void __iomem *mm1;
	u32 cg0 = 0, val = 1U;
	int rc;

	if (!v->vdec)
		return;
	mm1 = ioremap(PD10_MMSYS1_CFG_BASE, 0x1000U);
	if (mm1)
		cg0 = readl(mm1 + 0x00U);

	/* Stock H264SwDecInit @ 0x3700a: write 1 to VDEC+0x00 and poll until self-cleared to 0. */
	writel(1U, v->vdec + PD10_VDEC_GCON_00);
	rc = readl_poll_timeout_atomic(v->vdec + PD10_VDEC_GCON_00, val,
				       (val & 1U) == 0U, 10U, 5000U);
	dev_info(v->dev,
		 "VCODEC_VDEC_MTX NAME=V1_VDEC_MFV_ALIVE OK=%u RST_CLR=%u CG0=%08x VDEC=%08x/%08x/%08x/%08x LARB2=%08x/%08x\n",
		 (rc == 0 && (cg0 & (BIT(0) | BIT(1))) == 0U), rc == 0, cg0,
		 readl(v->vdec + PD10_VDEC_GCON_00),
		 readl(v->vdec + PD10_VDEC_GCON_04),
		 readl(v->vdec + PD10_VDEC_INT_ACK),
		 readl(v->vdec + PD10_VDEC_INT_STA),
		 readl(v->larb2 + PD10_LARB_STAT),
		 readl(v->larb2 + PD10_LARB_CON));
	if (mm1)
		iounmap(mm1);
}

static bool pd10_vcodec_selftest_jpeg_hw(struct pd10_vcodec_drv *v)
{
	struct pd10_vcodec_slot *sl = &v->slots[PD10_VCODEC_SLOT_JPEG];
	u8 *src_cpu = NULL, *tbl_cpu = NULL;
	dma_addr_t src_dma = 0, tbl_dma = 0;
	size_t sos_off;
	bool ok = false;

	if (!v->jpg_codec || !sl->irq_registered)
		return false;

	src_cpu = dma_alloc_coherent(v->dev, PD10_M4U_PAGE_SIZE, &src_dma, GFP_KERNEL);
	tbl_cpu = dma_alloc_coherent(v->dev, PD10_JPG_DEC_TBL_MIN_SZ, &tbl_dma, GFP_KERNEL);
	if (!src_cpu || !tbl_cpu)
		goto out;

	memset(src_cpu, 0, PD10_M4U_PAGE_SIZE);
	memcpy(src_cpu, pd10_jpeg_selftest_vec, sizeof(pd10_jpeg_selftest_vec));
	sos_off = pd10_jpeg_find_sos_data(src_cpu, sizeof(pd10_jpeg_selftest_vec));

	ok |= pd10_jpg_mtx_run_one(v, "V1_SOI_DU", src_cpu, src_dma,
				   sizeof(pd10_jpeg_selftest_vec), tbl_cpu, tbl_dma,
				   0U, 0U);
	ok |= pd10_jpg_mtx_run_one(v, "V2_SOI_ROW1", src_cpu, src_dma,
				   sizeof(pd10_jpeg_selftest_vec), tbl_cpu, tbl_dma,
				   0U, 1U);
	ok |= pd10_jpg_mtx_run_one(v, "V3_SOI_SKIP", src_cpu, src_dma,
				   sizeof(pd10_jpeg_selftest_vec), tbl_cpu, tbl_dma,
				   0U, 2U);
	if (sos_off > 0U)
		(void)pd10_jpg_mtx_run_one(v, "V4_OVF_IRQ", src_cpu, src_dma,
					   sizeof(pd10_jpeg_selftest_vec), tbl_cpu, tbl_dma,
					   (u32)sos_off, 0U);
	pd10_vcodec_selftest_mdp_brz(v, src_cpu, src_dma, tbl_cpu, tbl_dma);
	pd10_vcodec_selftest_vdec_alive(v);
out:
	if (tbl_cpu)
		dma_free_coherent(v->dev, PD10_JPG_DEC_TBL_MIN_SZ, tbl_cpu, tbl_dma);
	if (src_cpu)
		dma_free_coherent(v->dev, PD10_M4U_PAGE_SIZE, src_cpu, src_dma);
	return ok;
}

static bool pd10_vcodec_selftest_fhd_buf(struct pd10_vcodec_drv *v)
{
	const size_t pt_bytes = PD10_M4U_DEFAULT_ENTRIES * sizeof(u32);
	struct pd10_vdec_geom vg;
	u32 *pt_cpu = NULL;
	void *fhd_cpu = NULL;
	dma_addr_t pt_dma = 0, fhd_dma = 0;
	bool ok = false;

	if (pd10_vdec_calc_geom(1920U, 1080U, 4U, &vg) != 0)
		return false;
	v->fhd_frame_bytes = vg.frame_bytes;
	v->fhd_dpb_frames = vg.dpb_frames;
	v->fhd_dpb_bytes = vg.total_dpb_bytes;

	fhd_cpu = dma_alloc_coherent(v->dev, vg.frame_bytes, &fhd_dma, GFP_KERNEL | __GFP_NOWARN);
	if (!fhd_cpu || !pd10_m4u_pt_aligned((u64)fhd_dma))
		goto out;
	v->fhd_dma_lo = lower_32_bits(fhd_dma);

	pt_cpu = dma_alloc_coherent(v->dev, pt_bytes, &pt_dma, GFP_KERNEL | __GFP_NOWARN);
	if (pt_cpu && pd10_m4u_pt_aligned((u64)pt_dma)) {
		memset(pt_cpu, 0, pt_bytes);
		if (pd10_m4u_map_pages(pt_cpu, PD10_M4U_DEFAULT_APERTURE,
				       PD10_M4U_PAGE_SIZE, (u64)fhd_dma,
				       vg.frame_bytes, 0x002U) == 0 &&
		    pd10_m4u_unmap_pages(pt_cpu, PD10_M4U_DEFAULT_APERTURE,
					 PD10_M4U_PAGE_SIZE, vg.frame_bytes) == 0) {
			v->fhd_m4u_map_ok = true;
			ok = true;
		}
	}
out:
	if (pt_cpu)
		dma_free_coherent(v->dev, pt_bytes, pt_cpu, pt_dma);
	if (fhd_cpu)
		dma_free_coherent(v->dev, vg.frame_bytes, fhd_cpu, fhd_dma);
	return ok;
}

static int pd10_vcodec_open(struct inode *inode, struct file *filp)
{
	struct pd10_vcodec_drv *v = container_of(filp->private_data,
						 struct pd10_vcodec_drv, misc);

	filp->private_data = v;
	return 0;
}

static void pd10_vcodec_free_buf_locked(struct pd10_vcodec_drv *v, unsigned int idx)
{
	struct pd10_vcodec_buf *b = &v->bufs[idx];

	if (!b->in_use)
		return;
	if (b->m4u_mapped && v->m4u_pt_cpu) {
		mutex_lock(&v->m4u_lock);
		if (pd10_m4u_unmap_pages(v->m4u_pt_cpu, PD10_M4U_DEFAULT_APERTURE,
					 b->iova, b->size) == 0) {
			v->m4u_mapped_pages -= b->size / PD10_M4U_PAGE_SIZE;
			if (v->m4u_active)
				(void)pd10_vcodec_m4u_flush_locked(v);
		}
		mutex_unlock(&v->m4u_lock);
	}
	if (b->cpu)
		dma_free_coherent(v->dev, b->size, b->cpu, b->dma);
	if (v->buf_total_bytes >= b->size)
		v->buf_total_bytes -= b->size;
	else
		v->buf_total_bytes = 0ULL;
	memset(b, 0, sizeof(*b));
}

static int pd10_vcodec_release(struct inode *inode, struct file *filp)
{
	struct pd10_vcodec_drv *v = filp->private_data;
	unsigned int i;

	for (i = 0; i < PD10_VCODEC_SLOT_COUNT; i++) {
		struct pd10_vcodec_slot *sl = &v->slots[i];

		mutex_lock(&sl->lock);
		if (sl->owner == filp) {
			if (sl->irq_enabled) {
				disable_irq(sl->irq);
				sl->irq_enabled = false;
			}
			WRITE_ONCE(sl->owner, NULL);
			pd10_vcodec_clk_put(v);
		}
		mutex_unlock(&sl->lock);
	}
	mutex_lock(&v->buf_lock);
	for (i = 0; i < PD10_VCODEC_MAX_BUFS; i++) {
		if (v->bufs[i].in_use && v->bufs[i].owner == filp)
			pd10_vcodec_free_buf_locked(v, i);
	}
	mutex_unlock(&v->buf_lock);
	return 0;
}

static int pd10_vcodec_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct pd10_vcodec_drv *v = filp->private_data;
	unsigned long handle = vma->vm_pgoff;
	unsigned long map_len = vma->vm_end - vma->vm_start;
	struct pd10_vcodec_buf *b;
	int ret;

	if (handle == 0UL || handle > PD10_VCODEC_MAX_BUFS || !map_len)
		return -EINVAL;
	if (mutex_lock_interruptible(&v->buf_lock))
		return -ERESTARTSYS;
	b = &v->bufs[handle - 1UL];
	if (!b->in_use || b->owner != filp || !b->cpu) {
		mutex_unlock(&v->buf_lock);
		return -ENOENT;
	}
	if (map_len > b->size) {
		mutex_unlock(&v->buf_lock);
		return -EINVAL;
	}
	vma->vm_pgoff = 0;
	ret = dma_mmap_coherent(v->dev, vma, b->cpu, b->dma, map_len);
	mutex_unlock(&v->buf_lock);
	return ret;
}

static void __iomem *pd10_vcodec_slot_mmio(struct pd10_vcodec_drv *v, u32 slot)
{
	switch (slot) {
	case PD10_VCODEC_SLOT_VDEC:
		return v->vdec;
	case PD10_VCODEC_SLOT_VENC:
		return v->venc;
	case PD10_VCODEC_SLOT_JPEG:
		return v->jpg_codec;
	default:
		return NULL;
	}
}

static long pd10_vcodec_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	struct pd10_vcodec_drv *v = filp->private_data;

	switch (cmd) {
	case PD10_VCODEC_IOCTL_INFO: {
		struct pd10_vcodec_info info = {
			.abi_version = PD10_VCODEC_ABI_VERSION,
			.caps = (v->vdec ? PD10_VCODEC_CAP_VDEC_MMIO : 0U) |
				(v->venc ? PD10_VCODEC_CAP_VENC_MMIO : 0U) |
				(v->m4u_pt_cpu ? PD10_VCODEC_CAP_LARB2_M4U : 0U) |
				(v->m4u_active ? PD10_VCODEC_CAP_M4U_ACTIVE : 0U) |
				PD10_VCODEC_CAP_JPEG_PARSE |
				(v->jpg_codec ? PD10_VCODEC_CAP_JPEG_MMIO : 0U) |
				PD10_VCODEC_CAP_REG_IO |
				PD10_VCODEC_CAP_MMAP_BUF |
				PD10_VCODEC_CAP_FHD_1080P |
				PD10_VCODEC_CAP_CACHE_SYNC,
			.m4u_aperture_bytes = v->m4u_pt_cpu ? (u32)PD10_M4U_DEFAULT_APERTURE : 0U,
			.m4u_mapped_pages = v->m4u_mapped_pages,
			.vdec_irq_hits = (u32)atomic_read(&v->slots[PD10_VCODEC_SLOT_VDEC].irq_hits),
			.venc_irq_hits = (u32)atomic_read(&v->slots[PD10_VCODEC_SLOT_VENC].irq_hits),
			.m4u_fault_hits = (u32)atomic_read(&v->m4u_fault_hits),
			.jpeg_irq_hits = (u32)atomic_read(&v->slots[PD10_VCODEC_SLOT_JPEG].irq_hits),
		};

		return copy_to_user((void __user *)arg, &info, sizeof(info)) ? -EFAULT : 0;
	}
	case PD10_VCODEC_IOCTL_HW_LOCK: {
		struct pd10_vcodec_lock_req req;
		struct pd10_vcodec_slot *sl;
		int ret;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.slot >= PD10_VCODEC_SLOT_COUNT || req.timeout_ms == 0U ||
		    req.timeout_ms > PD10_VCODEC_MAX_TMO_MS)
			return -EINVAL;
		sl = &v->slots[req.slot];
		if (mutex_lock_interruptible(&sl->lock))
			return -ERESTARTSYS;
		if (sl->owner && sl->owner != filp) {
			mutex_unlock(&sl->lock);
			return -EBUSY;
		}
		if (!sl->owner) {
			ret = pd10_vcodec_clk_get(v);
			if (ret) {
				mutex_unlock(&sl->lock);
				return ret;
			}
			WRITE_ONCE(sl->owner, filp);
			if (sl->irq_registered && !sl->irq_enabled) {
				enable_irq(sl->irq);
				sl->irq_enabled = true;
			}
		}
		mutex_unlock(&sl->lock);
		return 0;
	}
	case PD10_VCODEC_IOCTL_HW_UNLOCK: {
		struct pd10_vcodec_lock_req req;
		struct pd10_vcodec_slot *sl;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.slot >= PD10_VCODEC_SLOT_COUNT)
			return -EINVAL;
		sl = &v->slots[req.slot];
		if (mutex_lock_interruptible(&sl->lock))
			return -ERESTARTSYS;
		if (sl->owner != filp) {
			mutex_unlock(&sl->lock);
			return -EPERM;
		}
		if (sl->irq_enabled) {
			disable_irq(sl->irq);
			sl->irq_enabled = false;
		}
		WRITE_ONCE(sl->owner, NULL);
		pd10_vcodec_clk_put(v);
		mutex_unlock(&sl->lock);
		return 0;
	}
	case PD10_VCODEC_IOCTL_WAIT_IRQ: {
		struct pd10_vcodec_wait_req req;
		struct pd10_vcodec_slot *sl;
		int seq;
		long rem;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.slot >= PD10_VCODEC_SLOT_COUNT || req.timeout_ms == 0U ||
		    req.timeout_ms > PD10_VCODEC_MAX_TMO_MS)
			return -EINVAL;
		sl = &v->slots[req.slot];
		if (READ_ONCE(sl->owner) != filp)
			return -EPERM;
		seq = atomic_read(&sl->irq_seq);
		rem = wait_event_interruptible_timeout(
			sl->wq, atomic_read(&sl->irq_seq) != seq,
			msecs_to_jiffies(req.timeout_ms));
		if (rem < 0)
			return -ERESTARTSYS;
		req.irq_status = READ_ONCE(sl->last_status);
		req.flags = (rem == 0) ? 1U : 0U;
		return copy_to_user((void __user *)arg, &req, sizeof(req)) ? -EFAULT : 0;
	}
	case PD10_VCODEC_IOCTL_BUF_ALLOC: {
		struct pd10_vcodec_buf_req req;
		unsigned int idx;
		void *cpu;
		dma_addr_t dma;
		u32 iova;
		int ret = 0;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (!req.size || (req.size & (PD10_M4U_PAGE_SIZE - 1U)) != 0U ||
		    req.size > PD10_VCODEC_MAX_BUF_SZ || req.flags != 0U)
			return -EINVAL;
		if (mutex_lock_interruptible(&v->buf_lock))
			return -ERESTARTSYS;
		for (idx = 0; idx < PD10_VCODEC_MAX_BUFS; idx++) {
			if (!v->bufs[idx].in_use)
				break;
		}
		if (idx == PD10_VCODEC_MAX_BUFS) {
			mutex_unlock(&v->buf_lock);
			return -ENOSPC;
		}
		if (v->buf_total_bytes + (u64)req.size > PD10_VDEC_MAX_POOL_BYTES) {
			mutex_unlock(&v->buf_lock);
			return -ENOMEM;
		}
		cpu = dma_alloc_coherent(v->dev, req.size, &dma, GFP_KERNEL | __GFP_NOWARN);
		if (!cpu) {
			mutex_unlock(&v->buf_lock);
			return -ENOMEM;
		}
		iova = lower_32_bits(dma);
		if (v->m4u_active && v->m4u_pt_cpu) {
			mutex_lock(&v->m4u_lock);
			if (req.size > (u32)PD10_M4U_DEFAULT_APERTURE - v->m4u_next_iova) {
				ret = -ENOSPC;
			} else {
				iova = v->m4u_next_iova;
				ret = pd10_m4u_map_pages(v->m4u_pt_cpu, PD10_M4U_DEFAULT_APERTURE,
							 iova, (u64)dma, req.size, v->m4u_pte_flags);
				if (!ret) {
					v->m4u_next_iova += req.size;
					v->m4u_mapped_pages += req.size / PD10_M4U_PAGE_SIZE;
					ret = pd10_vcodec_m4u_flush_locked(v);
				}
			}
			mutex_unlock(&v->m4u_lock);
			if (ret) {
				dma_free_coherent(v->dev, req.size, cpu, dma);
				mutex_unlock(&v->buf_lock);
				return ret;
			}
		}
		v->bufs[idx] = (struct pd10_vcodec_buf){
			.in_use = true,
			.owner = filp,
			.cpu = cpu,
			.dma = dma,
			.size = req.size,
			.iova = iova,
			.m4u_mapped = v->m4u_active && v->m4u_pt_cpu,
		};
		v->buf_total_bytes += req.size;
		req.handle = idx + 1U;
		req.iova = iova;
		if (copy_to_user((void __user *)arg, &req, sizeof(req))) {
			pd10_vcodec_free_buf_locked(v, idx);
			mutex_unlock(&v->buf_lock);
			return -EFAULT;
		}
		mutex_unlock(&v->buf_lock);
		return 0;
	}
	case PD10_VCODEC_IOCTL_BUF_FREE: {
		struct pd10_vcodec_buf_req req;
		unsigned int idx;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.handle == 0U || req.handle > PD10_VCODEC_MAX_BUFS)
			return -EINVAL;
		idx = req.handle - 1U;
		if (mutex_lock_interruptible(&v->buf_lock))
			return -ERESTARTSYS;
		if (!v->bufs[idx].in_use || v->bufs[idx].owner != filp) {
			mutex_unlock(&v->buf_lock);
			return -ENOENT;
		}
		if (v->bufs[idx].busy) {
			mutex_unlock(&v->buf_lock);
			return -EBUSY;
		}
		pd10_vcodec_free_buf_locked(v, idx);
		mutex_unlock(&v->buf_lock);
		return 0;
	}
	case PD10_VCODEC_IOCTL_REG_RW: {
		struct pd10_vcodec_reg_req req;
		struct pd10_vcodec_slot *sl;
		void __iomem *base;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (!pd10_vcodec_reg_offset_ok(req.slot, req.offset) ||
		    (req.flags != PD10_VCODEC_REG_READ && req.flags != PD10_VCODEC_REG_WRITE))
			return -EINVAL;
		base = pd10_vcodec_slot_mmio(v, req.slot);
		if (!base)
			return -ENODEV;
		sl = &v->slots[req.slot];
		if (mutex_lock_interruptible(&sl->lock))
			return -ERESTARTSYS;
		if (sl->owner != filp) {
			mutex_unlock(&sl->lock);
			return -EPERM;
		}
		if (req.flags == PD10_VCODEC_REG_WRITE)
			writel(req.value, base + req.offset);
		else
			req.value = readl(base + req.offset);
		mutex_unlock(&sl->lock);
		return copy_to_user((void __user *)arg, &req, sizeof(req)) ? -EFAULT : 0;
	}
	case PD10_VCODEC_IOCTL_JPEG_DEC: {
		struct pd10_vcodec_jpeg_req req;
		struct pd10_vcodec_slot *sl = &v->slots[PD10_VCODEC_SLOT_JPEG];
		unsigned int sidx, tidx;
		const u8 *src_cpu;
		dma_addr_t src_dma, tbl_dma;
		bool timed_out = false;
		int ret;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (!req.src_handle || req.src_handle > PD10_VCODEC_MAX_BUFS ||
		    !req.tbl_handle || req.tbl_handle > PD10_VCODEC_MAX_BUFS ||
		    req.src_handle == req.tbl_handle ||
		    req.timeout_ms == 0U || req.timeout_ms > PD10_VCODEC_MAX_TMO_MS)
			return -EINVAL;
		sidx = req.src_handle - 1U;
		tidx = req.tbl_handle - 1U;

		if (mutex_lock_interruptible(&sl->lock))
			return -ERESTARTSYS;
		if (sl->owner != filp) {
			mutex_unlock(&sl->lock);
			return -EPERM;
		}
		if (mutex_lock_interruptible(&v->buf_lock)) {
			mutex_unlock(&sl->lock);
			return -ERESTARTSYS;
		}
		if (!v->bufs[sidx].in_use || v->bufs[sidx].owner != filp ||
		    !v->bufs[tidx].in_use || v->bufs[tidx].owner != filp ||
		    !req.src_size || req.src_size > v->bufs[sidx].size ||
		    v->bufs[tidx].size < PD10_JPG_DEC_TBL_MIN_SZ) {
			mutex_unlock(&v->buf_lock);
			mutex_unlock(&sl->lock);
			return -EINVAL;
		}
		if (v->bufs[sidx].busy || v->bufs[tidx].busy) {
			mutex_unlock(&v->buf_lock);
			mutex_unlock(&sl->lock);
			return -EBUSY;
		}
		v->bufs[sidx].busy = true;
		v->bufs[tidx].busy = true;
		src_cpu = v->bufs[sidx].cpu;
		src_dma = v->bufs[sidx].dma;
		tbl_dma = v->bufs[tidx].dma;
		mutex_unlock(&v->buf_lock);

		ret = pd10_vcodec_jpeg_run_hw(v, src_cpu, src_dma, req.src_size,
					      tbl_dma, req.timeout_ms,
					      &req.int_status, &req.hw_status,
					      &req.mcu_cnt, &req.file_brp,
					      &timed_out);

		mutex_lock(&v->buf_lock);
		v->bufs[sidx].busy = false;
		v->bufs[tidx].busy = false;
		mutex_unlock(&v->buf_lock);
		mutex_unlock(&sl->lock);
		if (ret)
			return ret;
		if (copy_to_user((void __user *)arg, &req, sizeof(req)))
			return -EFAULT;
		return timed_out ? -ETIMEDOUT : 0;
	}
	case PD10_VCODEC_IOCTL_CACHE_SYNC: {
		struct pd10_vcodec_sync_req req;
		struct pd10_vcodec_buf *b;
		u32 len;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.handle == 0U || req.handle > PD10_VCODEC_MAX_BUFS ||
		    (req.dir != PD10_VCODEC_SYNC_TO_DEVICE &&
		     req.dir != PD10_VCODEC_SYNC_FROM_DEVICE))
			return -EINVAL;
		if (mutex_lock_interruptible(&v->buf_lock))
			return -ERESTARTSYS;
		b = &v->bufs[req.handle - 1U];
		if (!b->in_use || b->owner != filp) {
			mutex_unlock(&v->buf_lock);
			return -ENOENT;
		}
		if (req.offset > b->size) {
			mutex_unlock(&v->buf_lock);
			return -EINVAL;
		}
		len = req.size ? req.size : (b->size - req.offset);
		if (len == 0U || len > b->size - req.offset) {
			mutex_unlock(&v->buf_lock);
			return -EINVAL;
		}
		if (req.dir == PD10_VCODEC_SYNC_TO_DEVICE) {
			dma_wmb();
			dma_sync_single_for_device(v->dev, b->dma + req.offset, len, DMA_TO_DEVICE);
		} else {
			dma_sync_single_for_cpu(v->dev, b->dma + req.offset, len, DMA_FROM_DEVICE);
			dma_rmb();
		}
		mutex_unlock(&v->buf_lock);
		return 0;
	}
	default:
		return -ENOTTY;
	}
}

static const struct file_operations pd10_vcodec_fops = {
	.owner          = THIS_MODULE,
	.open           = pd10_vcodec_open,
	.release        = pd10_vcodec_release,
	.mmap           = pd10_vcodec_mmap,
	.unlocked_ioctl = pd10_vcodec_ioctl,
};

static ssize_t vcodec_info_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct pd10_vcodec_drv *v = dev_get_drvdata(dev);

	return sysfs_emit(buf,
		"VCODEC_DRV=5 CLK_OK=%u NCLKS=%d LARB0=%08x/%08x/%08x LARB2=%08x/%08x/%08x VDEC=%08x/%08x/%08x/%08x VENC=%08x/%08x/%08x JPG_DMA=%08x/%08x JPG_HW=INT:%08x/STA:%08x/MCU:%u/BRP:%08x/IRQS:%u/TBL_NZ:%u/TMO:%u FHD_BUF=%u(%u/%u/%08x) IRQ_REG=%u/%u/%u/%u SPUR=%d/%d/%d/%d M4U_PT=%u M4U_ACT=%u JPG_PARSE=%u MTX=%u/%u/%u/%u/%u/%u VCODEC_DEV=%u\n",
		v->clk_ok, v->nclks,
		v->larb0_stat, v->larb0_con, v->larb0_mmu,
		v->larb2_stat, v->larb2_con, v->larb2_mmu,
		v->vdec_00, v->vdec_04, v->vdec_ack, v->vdec_sta,
		v->venc_00, v->venc_6c, v->venc_sta,
		v->jpg_dma_00, v->jpg_dma_0c,
		v->jpg_st_int, v->jpg_st_hw, v->jpg_st_mcu, v->jpg_st_brp,
		v->jpg_st_irqs, v->jpg_st_tbl_nz, v->jpg_st_timeout,
		v->fhd_buf_ok, v->fhd_frame_bytes, v->fhd_dpb_frames, v->fhd_dma_lo,
		v->slots[PD10_VCODEC_SLOT_VDEC].irq_registered,
		v->slots[PD10_VCODEC_SLOT_VENC].irq_registered,
		v->m4u_irq_registered,
		v->slots[PD10_VCODEC_SLOT_JPEG].irq_registered,
		atomic_read(&v->slots[PD10_VCODEC_SLOT_VDEC].spurious),
		atomic_read(&v->slots[PD10_VCODEC_SLOT_VENC].spurious),
		atomic_read(&v->m4u_fault_hits),
		atomic_read(&v->slots[PD10_VCODEC_SLOT_JPEG].spurious),
		v->m4u_pt_ok, v->m4u_active, v->jpeg_parse_ok,
		v->mtx_ok[0], v->mtx_ok[1], v->mtx_ok[2], v->mtx_ok[3], v->mtx_ok[4], v->mtx_ok[5],
		v->dev_registered);
}
static DEVICE_ATTR_RO(vcodec_info);

static struct attribute *pd10_vcodec_attrs[] = {
	&dev_attr_vcodec_info.attr,
	NULL,
};
static const struct attribute_group pd10_vcodec_group = {
	.attrs = pd10_vcodec_attrs,
};

static int pd10_vcodec_drv_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct pd10_vcodec_drv *v;
	struct pd10_jpeg_geom g;
	struct resource *res;
	unsigned int i;
	int ret;

	if (!of_machine_is_compatible("yecon,pd10"))
		return -ENODEV;

	v = devm_kzalloc(dev, sizeof(*v), GFP_KERNEL);
	if (!v)
		return -ENOMEM;
	v->dev = dev;
	mutex_init(&v->clk_lock);
	mutex_init(&v->m4u_lock);
	mutex_init(&v->buf_lock);
	v->m4u_next_iova = PD10_M4U_PAGE_SIZE;
	for (i = 0; i < PD10_VCODEC_SLOT_COUNT; i++) {
		mutex_init(&v->slots[i].lock);
		init_waitqueue_head(&v->slots[i].wq);
	}

	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
	if (ret)
		return ret;

	v->vdec = devm_platform_ioremap_resource_byname(pdev, "vdec");
	if (IS_ERR(v->vdec))
		return PTR_ERR(v->vdec);
	v->venc = devm_platform_ioremap_resource_byname(pdev, "venc");
	if (IS_ERR(v->venc))
		return PTR_ERR(v->venc);
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-larb2");
	if (!res)
		return -ENODEV;
	v->larb2 = devm_ioremap(dev, res->start, resource_size(res));
	if (!v->larb2)
		return -ENOMEM;
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-larb0");
	if (res)
		v->larb0 = devm_ioremap(dev, res->start, resource_size(res));
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "jpeg-dma");
	if (res)
		v->jpg_dma = devm_ioremap(dev, res->start, resource_size(res));
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "jpeg-codec");
	if (res)
		v->jpg_codec = devm_ioremap(dev, res->start, resource_size(res));
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-common");
	if (res)
		v->smi_common = devm_ioremap(dev, res->start, resource_size(res));

	v->nclks = devm_clk_bulk_get_all(dev, &v->clks);
	if (v->nclks <= 0)
		return v->nclks ? v->nclks : -EINVAL;

	v->slots[PD10_VCODEC_SLOT_VDEC].irq = platform_get_irq_optional(pdev, 0);
	v->slots[PD10_VCODEC_SLOT_VENC].irq = platform_get_irq_optional(pdev, 1);
	v->m4u_irq = platform_get_irq_optional(pdev, 2);
	v->slots[PD10_VCODEC_SLOT_JPEG].irq = platform_get_irq_optional(pdev, 3);

	/* M4U page-table installation stays opt-in and OFF by default (bypass DMA). */
	v->m4u_opt_in = of_property_read_bool(dev->of_node, "yecon,m4u-enable");
	if (v->m4u_opt_in) {
		if (of_property_read_u32(dev->of_node, "mediatek,pte-flags", &v->m4u_pte_flags) ||
		    !pd10_m4u_pte_flags_ok(v->m4u_pte_flags)) {
			dev_warn(dev, "Invalid mediatek,pte-flags; keeping M4U bypass\n");
			v->m4u_opt_in = false;
		} else {
			v->m4u_pt_cpu = dmam_alloc_coherent(
				dev, PD10_M4U_DEFAULT_ENTRIES * sizeof(u32),
				&v->m4u_pt_dma, GFP_KERNEL);
			v->m4u_prot_cpu = dmam_alloc_coherent(
				dev, PD10_M4U_PAGE_SIZE, &v->m4u_prot_dma, GFP_KERNEL);
			if (!v->m4u_pt_cpu || !pd10_m4u_pt_aligned((u64)v->m4u_pt_dma) ||
			    !v->m4u_prot_cpu || !pd10_m4u_protect_pa_aligned((u64)v->m4u_prot_dma)) {
				dev_warn(dev, "M4U PT/protect alloc failed; keeping M4U bypass\n");
				v->m4u_pt_cpu = NULL;
				v->m4u_opt_in = false;
			} else {
				memset(v->m4u_pt_cpu, 0, PD10_M4U_DEFAULT_ENTRIES * sizeof(u32));
			}
		}
	}

	if (v->slots[PD10_VCODEC_SLOT_VDEC].irq > 0) {
		ret = devm_request_irq(dev, v->slots[PD10_VCODEC_SLOT_VDEC].irq,
				       pd10_vcodec_vdec_isr,
				       IRQF_TRIGGER_LOW | IRQF_NO_AUTOEN,
				       "pd10-vdec", v);
		if (!ret)
			v->slots[PD10_VCODEC_SLOT_VDEC].irq_registered = true;
	}
	if (v->slots[PD10_VCODEC_SLOT_VENC].irq > 0) {
		ret = devm_request_irq(dev, v->slots[PD10_VCODEC_SLOT_VENC].irq,
				       pd10_vcodec_venc_isr,
				       IRQF_TRIGGER_LOW | IRQF_NO_AUTOEN,
				       "pd10-venc", v);
		if (!ret)
			v->slots[PD10_VCODEC_SLOT_VENC].irq_registered = true;
	}
	if (v->m4u_irq > 0) {
		ret = devm_request_irq(dev, v->m4u_irq, pd10_vcodec_m4u_isr,
				       IRQF_TRIGGER_HIGH | IRQF_NO_AUTOEN,
				       "pd10-larb2-m4u", v);
		if (!ret)
			v->m4u_irq_registered = true;
	}
	if (v->slots[PD10_VCODEC_SLOT_JPEG].irq > 0) {
		ret = devm_request_irq(dev, v->slots[PD10_VCODEC_SLOT_JPEG].irq,
				       pd10_vcodec_jpeg_isr,
				       IRQF_TRIGGER_LOW | IRQF_NO_AUTOEN,
				       "pd10-jpeg", v);
		if (!ret)
			v->slots[PD10_VCODEC_SLOT_JPEG].irq_registered = true;
	}

	/* Run 1-boot non-destructive verification matrix across Stages 3c, 4, and 5. */
	ret = pd10_vcodec_clk_get(v);
	if (ret == 0) {
		v->clk_ok = true;
		v->vdec_00 = readl(v->vdec + PD10_VDEC_GCON_00);
		v->vdec_04 = readl(v->vdec + PD10_VDEC_GCON_04);
		v->vdec_ack = readl(v->vdec + PD10_VDEC_INT_ACK);
		v->vdec_sta = readl(v->vdec + PD10_VDEC_INT_STA);
		v->venc_00 = readl(v->venc + PD10_VENC_CTRL_00);
		v->venc_6c = readl(v->venc + PD10_VENC_STA_6C);
		v->venc_sta = readl(v->venc + PD10_VENC_INT_STA);
		v->larb2_stat = readl(v->larb2 + PD10_LARB_STAT);
		v->larb2_con = readl(v->larb2 + PD10_LARB_CON);
		v->larb2_mmu = readl(v->larb2 + PD10_LARB_MMU_EN);
		if (v->larb0) {
			v->larb0_stat = readl(v->larb0 + PD10_LARB_STAT);
			v->larb0_con = readl(v->larb0 + PD10_LARB_CON);
			v->larb0_mmu = readl(v->larb0 + PD10_LARB_MMU_EN);
		}
		if (v->jpg_dma) {
			v->jpg_dma_00 = readl(v->jpg_dma + 0x0000U);
			v->jpg_dma_0c = readl(v->jpg_dma + 0x000cU);
		}
		if (v->m4u_opt_in && v->m4u_pt_cpu && v->smi_common) {
			v->m4u_old_pt = readl(v->larb2 + PD10_M4U_PT_BASE);
			writel(lower_32_bits(v->m4u_pt_dma), v->larb2 + PD10_M4U_PT_BASE);
			writel(lower_32_bits(v->m4u_prot_dma), v->larb2 + PD10_M4U_IVRP_PADDR);
			if (pd10_vcodec_m4u_flush_locked(v) == 0) {
				v->m4u_active = true;
				if (v->m4u_irq_registered)
					enable_irq(v->m4u_irq);
			}
		}
		if (selftest)
			v->mtx_ok[3] = pd10_vcodec_selftest_jpeg_hw(v);
		pd10_vcodec_clk_put(v);
	}

	if (selftest) {
		v->m4u_pt_ok = pd10_vcodec_selftest_m4u_pt(dev);
		v->fhd_buf_ok = pd10_vcodec_selftest_fhd_buf(v);
	}
	v->jpeg_parse_ok = (pd10_jpeg_header_parse(pd10_jpeg_selftest_vec,
						   sizeof(pd10_jpeg_selftest_vec), &g) == 0 &&
			    g.format == PD10_JPEG_FMT_YUV420 && g.width == 16U && g.height == 16U);

	v->mtx_ok[0] = v->clk_ok && (v->larb0 != NULL) && (v->larb2 != NULL) &&
		       (v->larb0_con != 0U) && (v->larb2_con != 0U);
	v->mtx_ok[1] = v->slots[PD10_VCODEC_SLOT_VDEC].irq_registered &&
		       v->slots[PD10_VCODEC_SLOT_VENC].irq_registered &&
		       v->m4u_irq_registered &&
		       v->slots[PD10_VCODEC_SLOT_JPEG].irq_registered &&
		       atomic_read(&v->slots[PD10_VCODEC_SLOT_VDEC].spurious) == 0 &&
		       atomic_read(&v->slots[PD10_VCODEC_SLOT_VENC].spurious) == 0 &&
		       atomic_read(&v->slots[PD10_VCODEC_SLOT_JPEG].spurious) == 0;
	v->mtx_ok[2] = v->m4u_pt_ok && v->jpeg_parse_ok;
	v->mtx_ok[4] = v->clk_ok && (v->vdec_sta == 0U) && (v->venc_sta == 0U);
	v->mtx_ok[5] = v->fhd_buf_ok;

	v->misc.minor = MISC_DYNAMIC_MINOR;
	v->misc.name = "pd10-vcodec";
	v->misc.fops = &pd10_vcodec_fops;
	ret = misc_register(&v->misc);
	if (ret)
		return ret;
	v->dev_registered = true;

	platform_set_drvdata(pdev, v);
	ret = devm_device_add_group(dev, &pd10_vcodec_group);
	if (ret)
		dev_warn(dev, "Vcodec sysfs unavailable: %d\n", ret);

	dev_info(dev, "VCODEC_MTX NAME=T1_CLK_LARB OK=%u NCLKS=%d LARB0=%08x/%08x LARB2=%08x/%08x\n",
		 v->mtx_ok[0], v->nclks, v->larb0_con, v->larb0_mmu, v->larb2_con, v->larb2_mmu);
	dev_info(dev, "VCODEC_MTX NAME=T2_IRQ_CLEAN OK=%u REG=%u/%u/%u/%u SPUR=%d/%d/%d/%d\n",
		 v->mtx_ok[1],
		 v->slots[PD10_VCODEC_SLOT_VDEC].irq_registered,
		 v->slots[PD10_VCODEC_SLOT_VENC].irq_registered,
		 v->m4u_irq_registered,
		 v->slots[PD10_VCODEC_SLOT_JPEG].irq_registered,
		 atomic_read(&v->slots[PD10_VCODEC_SLOT_VDEC].spurious),
		 atomic_read(&v->slots[PD10_VCODEC_SLOT_VENC].spurious),
		 atomic_read(&v->m4u_fault_hits),
		 atomic_read(&v->slots[PD10_VCODEC_SLOT_JPEG].spurious));
	dev_info(dev, "VCODEC_MTX NAME=T3_M4U_PT OK=%u PT_TEST=%u ACTIVE=%u JPG_PARSE=%u\n",
		 v->mtx_ok[2], v->m4u_pt_ok, v->m4u_active, v->jpeg_parse_ok);
	dev_info(dev, "VCODEC_MTX NAME=T4_JPEG_HW_DEC OK=%u INT=%08x STA=%08x MCU=%u BRP=%08x IRQS=%u TBL_NZ=%u TMO=%u\n",
		 v->mtx_ok[3], v->jpg_st_int, v->jpg_st_hw, v->jpg_st_mcu,
		 v->jpg_st_brp, v->jpg_st_irqs, v->jpg_st_tbl_nz, v->jpg_st_timeout);
	dev_info(dev, "VCODEC_MTX NAME=T5_VDEC_VENC OK=%u VDEC=%08x/%08x/%08x/%08x VENC=%08x/%08x/%08x\n",
		 v->mtx_ok[4], v->vdec_00, v->vdec_04, v->vdec_ack, v->vdec_sta,
		 v->venc_00, v->venc_6c, v->venc_sta);
	dev_info(dev, "VCODEC_MTX NAME=T6_FHD_1080P_BUF OK=%u FRAME_B=%u DPB_N=%u DPB_B=%u DMA=%08x M4U_MAP=%u\n",
		 v->mtx_ok[5], v->fhd_frame_bytes, v->fhd_dpb_frames,
		 v->fhd_dpb_bytes, v->fhd_dma_lo, v->fhd_m4u_map_ok);
	return 0;
}

static void pd10_vcodec_drv_cleanup(struct pd10_vcodec_drv *v)
{
	if (!v)
		return;
	if (v->dev_registered)
		misc_deregister(&v->misc);
	if (v->m4u_active) {
		if (v->m4u_irq_registered)
			disable_irq(v->m4u_irq);
		if (pd10_vcodec_clk_get(v) == 0) {
			writel(0U, v->larb2 + PD10_LARB_MMU_EN);
			writel(v->m4u_old_pt, v->larb2 + PD10_M4U_PT_BASE);
			(void)pd10_vcodec_m4u_flush_locked(v);
			pd10_vcodec_clk_put(v);
		}
		v->m4u_active = false;
	}
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 11, 0)
static void pd10_vcodec_drv_remove(struct platform_device *pdev)
{
	pd10_vcodec_drv_cleanup(platform_get_drvdata(pdev));
}
#else
static int pd10_vcodec_drv_remove(struct platform_device *pdev)
{
	pd10_vcodec_drv_cleanup(platform_get_drvdata(pdev));
	return 0;
}
#endif

static const struct of_device_id pd10_vcodec_drv_ids[] = {
	{ .compatible = "yecon,pd10-vcodec-drv" },
	{ .compatible = "yecon,pd10-vcodec-probe" },
	{ }
};
MODULE_DEVICE_TABLE(of, pd10_vcodec_drv_ids);

static struct platform_driver pd10_vcodec_drv = {
	.probe = pd10_vcodec_drv_probe,
	.remove = pd10_vcodec_drv_remove,
	.driver = {
		.name = "pd10-vcodec-drv",
		.of_match_table = pd10_vcodec_drv_ids,
	},
};
module_platform_driver(pd10_vcodec_drv);
MODULE_LICENSE("GPL");
