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
#include <linux/crc32.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/firmware.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/math64.h>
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

#include "pd10-flip.h"
#include "pd10-vcodec-m4u.h"
#include "pd10-vcodec-uapi.h"

#define PD10_VCODEC_MAX_BUFS    32U
#define PD10_VCODEC_MAX_BUF_SZ  (8U * 1024U * 1024U)
#define PD10_VCODEC_MAX_TMO_MS  5000U
#define PD10_VCODEC_SELFTEST_MS 150U

static bool selftest = true;
module_param(selftest, bool, 0444);
MODULE_PARM_DESC(selftest, "Run boot-time JPEG/MDP/VDEC hardware selftest matrix");

#define PD10_MFV_FW_NAME "pd10-mfv-h264.bin"
#define PD10_MFV_FW_SIZE 6864U
#define PD10_MFV_FW_HEADER 16U
#define PD10_MFV_FW_CRC32 0xd3438830U
#define PD10_MFV_IRQ_ENABLE 0x008U
#define PD10_MFV_FW_DMA_START 0x080U
#define PD10_MFV_FW_DMA_ADDR 0x084U
#define PD10_MFV_FW_ID 0x43cU
#define PD10_MFV_FW_DMA_DONE BIT(1)
#define PD10_MFV_H264_ID 5U

static bool mfv_firmware_test;
module_param(mfv_firmware_test, bool, 0444);
MODULE_PARM_DESC(mfv_firmware_test, "Qualify stock H.264 MFV firmware DMA at probe");

/* At most one ROM upload per driver lifetime, including after a timeout/rebind. */
static atomic_t mfv_fw_upload_started = ATOMIC_INIT(0);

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
	void __iomem *mdp_mm1;
	void __iomem *mdp_larb1;
	void __iomem *mdp_rdma0;
	void __iomem *mdp_prz0;
	void __iomem *mdp_rot0;
	struct mutex mdp_lock;
	bool mdp_ready;
	u32 mdp_xr24_con;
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
	int mfv_fw_result, mfv_fw_id_result;
	u32 mfv_fw_status, mfv_fw_id;
	u32 mfv_fw_id_before_reset, mfv_fw_id_after_reset, mfv_fw_id_at_dma_done;
	bool mfv_fw_reset_ok, mfv_fw_dma_started, mfv_fw_quarantined;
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

static DEFINE_MUTEX(pd10_vcodec_active_lock);
static struct pd10_vcodec_drv *pd10_vcodec_active;

static u32 pd10_mdp_calc_ratio_kern(u32 src_dim, u32 dst_dim)
{
	if (src_dim <= 1U || dst_dim <= 1U || src_dim == dst_dim)
		return 0x00100000U;
	return (u32)div_u64((((u64)(src_dim - 1U)) << 20) + (u64)((dst_dim - 1U) / 2U),
			    dst_dim - 1U);
}

static void pd10_mdp_rotdma_start(void __iomem *rot, dma_addr_t dst_dma,
				  u32 out_w, u32 out_h)
{
	u32 dst_stride = out_w * 2U;

	/* Stock libmhalmdp.so ROTDMA_I::_Config: +0x200=0 selects mem2mem mode. */
	pd10_mdp_reset(rot, true);
	writel(0x00330000U, rot + 0x00U);       /* IRQ_FLAG_CLR */
	writel(0x00000033U, rot + 0x08U);       /* IRQ_EN */
	writel(0x00008000U, rot + 0x18U);       /* CFG direct mode */
	writel(0U, rot + 0x20U);
	writel(0U, rot + 0x78U);
	writel(0U, rot + 0x200U);
	writel(0U, rot + 0x300U);
	writel(0xc2004000U, rot + 0x308U);      /* ROT SYSRAM Y start */
	writel(0xc2004000U, rot + 0x310U);      /* ROT SYSRAM Y cur */
	writel(0xc200c000U, rot + 0x380U);      /* ROT SYSRAM UV start (32 KiB after Y for 1024x600) */
	writel(0xc200c000U, rot + 0x388U);      /* ROT SYSRAM UV cur */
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
	writel(1U, rot + 0x30U);                      /* EN=1 */
}

static void pd10_mdp_rdma0_start(void __iomem *rdma0, dma_addr_t src_dma,
				 dma_addr_t u_dma, dma_addr_t v_dma,
				 u32 src_w, u32 src_h, u32 src_stride, u32 con_val)
{
	/* Stock libmhalmdp.so RDMA_I::_Config (0x17c1e..0x17ca0). */
	pd10_mdp_reset(rdma0, false);
	writel((src_h << 16) | src_w, rdma0 + 0x34cU); /* SRC_W_H */
	writel(src_stride, rdma0 + 0x354U);            /* SRC_W_IN_BYTE */
	writel((src_h << 16) | src_w, rdma0 + 0x358U); /* CLIP_W_H */
	writel(src_stride, rdma0 + 0x35cU);            /* CLIP_W_IN_BYTE */
	writel(con_val, rdma0 + 0x360U);               /* CON (RGB565 / I420 / XRGB8888) */
	writel(0U, rdma0 + 0x370U);
	writel(0x00230000U, rdma0 + 0x00U);            /* IRQ_FLAG_CLR */
	writel(0x00000023U, rdma0 + 0x08U);            /* IRQ_EN */
	writel(0U, rdma0 + 0x18U);
	writel(0U, rdma0 + 0x20U);
	writel(0U, rdma0 + 0x28U);
	writel(0U, rdma0 + 0x78U);
	writel(lower_32_bits(src_dma), rdma0 + 0x340U); /* Y / RGB src PA */
	writel(lower_32_bits(u_dma), rdma0 + 0x344U);   /* U src PA */
	writel(lower_32_bits(v_dma), rdma0 + 0x348U);   /* V src PA */
	writel(1U, rdma0 + 0x30U);                      /* EN=1 */
}

static int pd10_mdp_run_blit(struct pd10_vcodec_drv *v,
			     dma_addr_t src_dma, dma_addr_t u_dma, dma_addr_t v_dma,
			     dma_addr_t dst_dma, u32 fmt,
			     u32 src_w, u32 src_h, u32 src_stride,
			     u32 dst_w, u32 dst_h, u32 timeout_ms)
{
	const u32 cg0_mask = BIT(7);  /* MM10_SMI_LARB1_EMI */
	const u32 cg1_mask = BIT(12); /* RGB_ROT0 */
	const u32 cg2_mask = BIT(7);  /* MM12_SMI_LARB1 */
	void __iomem *mm1 = v->mdp_mm1;
	void __iomem *rdma0 = v->mdp_rdma0;
	void __iomem *prz0 = v->mdp_prz0;
	void __iomem *rot0 = v->mdp_rot0;
	u32 cg0_before, cg1_before, cg2_before;
	u32 mout_10c, mout_114, mout_128, rdma0_mout_en, mout_138, rdma0_con_190;
	u32 mout_150, mout_158, mout_15c, prz0_mout_en, prz0_mout_sel, prz0_mout_con;
	u32 con_val, sta = 0U;
	int ret;

	if (!v->mdp_ready || !mm1 || !rdma0 || !prz0 || !rot0)
		return -ENODEV;
	if (src_w < 16U || src_w > 1920U || (src_w & 1U) ||
	    src_h < 16U || src_h > 1088U || (src_h & 1U) ||
	    dst_w < 16U || dst_w > 1920U || (dst_w & 1U) ||
	    dst_h < 16U || dst_h > 1088U || (dst_h & 1U) ||
	    !src_dma || !dst_dma || !src_stride)
		return -EINVAL;
	if (fmt == PD10_VCODEC_FMT_RGB565) {
		con_val = 0x8000f082U;
	} else if (fmt == PD10_VCODEC_FMT_I420) {
		if (!u_dma || !v_dma)
			return -EINVAL;
		con_val = 0x8a69f085U;
	} else if (fmt == PD10_VCODEC_FMT_XRGB8888) {
		con_val = v->mdp_xr24_con ? v->mdp_xr24_con : 0x8000f080U;
	} else {
		return -EINVAL;
	}
	if (timeout_ms == 0U || timeout_ms > PD10_VCODEC_MAX_TMO_MS)
		timeout_ms = 250U;

	if (mutex_lock_interruptible(&v->mdp_lock))
		return -ERESTARTSYS;
	ret = pd10_vcodec_clk_get(v);
	if (ret) {
		mutex_unlock(&v->mdp_lock);
		return ret;
	}

	cg0_before = readl(mm1 + 0x00U);
	cg1_before = readl(mm1 + 0x04U);
	cg2_before = readl(mm1 + 0x08U);
	writel(cg0_mask, mm1 + 0x20U);
	writel(cg1_mask, mm1 + 0x24U);
	writel(cg2_mask, mm1 + 0x28U);

	mout_10c = readl(mm1 + 0x10cU);
	mout_114 = readl(mm1 + 0x114U);
	mout_128 = readl(mm1 + 0x128U);
	rdma0_mout_en = readl(mm1 + 0x130U);
	mout_138 = readl(mm1 + 0x138U);
	mout_150 = readl(mm1 + 0x150U);
	mout_158 = readl(mm1 + 0x158U);
	mout_15c = readl(mm1 + 0x15cU);
	prz0_mout_en = readl(mm1 + 0x160U);
	prz0_mout_sel = readl(mm1 + 0x168U);
	prz0_mout_con = readl(mm1 + 0x16cU);
	rdma0_con_190 = readl(mm1 + 0x190U);

	/* Clean stage reset before programming RDMA0 -> PRZ0 -> RGB_ROT0. */
	writel(0U, mm1 + 0x130U); writel(1U, mm1 + 0x134U); writel(0U, mm1 + 0x134U);
	writel(0U, mm1 + 0x150U); writel(1U, mm1 + 0x154U); writel(0U, mm1 + 0x154U);
	writel(0U, mm1 + 0x160U); writel(1U, mm1 + 0x164U); writel(0U, mm1 + 0x164U);
	writel(0x00010000U, prz0 + 0x04U); writel(0U, prz0 + 0x04U);

	writel(0x04U, mm1 + 0x138U); /* RDMA0_MOUT_SEL -> MOUT */
	writel(0x00U, mm1 + 0x190U);
	writel(1U, mm1 + 0x130U);
	writel(0U, mm1 + 0x10cU);    /* MOUT_ISEL = RDMA0 */
	writel(0x02U, mm1 + 0x158U); /* MOUT_SEL = PRZ0 */
	writel(0U, mm1 + 0x15cU);
	writel(1U, mm1 + 0x150U);
	writel(0U, mm1 + 0x114U);    /* PRZ0_ISEL = MOUT */
	writel(0x02U, mm1 + 0x168U); /* PRZ0_MOUT_SEL = RGB_ROT0 */
	writel(0U, mm1 + 0x16cU);
	if (src_w == dst_w && src_h == dst_h) {
		writel(0x00008000U, prz0 + 0x00U); /* PRZ0 bypass */
		writel(0U, prz0 + 0x04U);
		writel(1U, mm1 + 0x160U);
	} else {
		u32 rx = pd10_mdp_calc_ratio_kern(src_w, dst_w);
		u32 ry = pd10_mdp_calc_ratio_kern(src_h, dst_h);

		writel(0x01e00e40U, prz0 + 0x00U);
		writel((src_h << 16) | src_w, prz0 + 0xf0U);
		writel((src_h << 16) | src_w, prz0 + 0x10U);
		writel((dst_h << 16) | dst_w, prz0 + 0x14U);
		writel(0x0000000fU, prz0 + 0xf4U);
		writel(0x0000000fU, prz0 + 0xf8U);
		writel(rx, prz0 + 0x18U);
		writel(ry, prz0 + 0x1cU);
		writel(0x00000101U, prz0 + 0x40U);
		writel(1U, mm1 + 0x160U);
		writel(1U, prz0 + 0x04U);
	}
	writel(0U, mm1 + 0x128U); /* RGBROT0_ISEL = PRZ0 */

	dma_wmb();
	pd10_mdp_rotdma_start(rot0, dst_dma, dst_w, dst_h);
	pd10_mdp_rdma0_start(rdma0, src_dma, u_dma, v_dma, src_w, src_h, src_stride, con_val);

	/* Fast poll for small blits, sleeping poll for full-screen frames (replaces udelay(500)). */
	ret = readl_poll_timeout_atomic(rot0 + 0x00U, sta,
					((sta & 1U) != 0U) && (readl(rot0 + 0x30U) == 0U),
					10U, 500U);
	if (ret == -ETIMEDOUT)
		ret = readl_poll_timeout(rot0 + 0x00U, sta,
					 ((sta & 1U) != 0U) && (readl(rot0 + 0x30U) == 0U),
					 150U, timeout_ms * 1000U);
	dma_rmb();

	/* Restore clean idle state and prior MMSYS1 mux/CG bits. */
	writel(0U, mm1 + 0x130U); writel(1U, mm1 + 0x134U); writel(0U, mm1 + 0x134U);
	writel(0U, mm1 + 0x160U); writel(0x00010000U, prz0 + 0x04U); writel(0U, prz0 + 0x04U);
	writel(1U, mm1 + 0x164U); writel(0U, mm1 + 0x164U);
	writel(0U, mm1 + 0x150U); writel(1U, mm1 + 0x154U); writel(0U, mm1 + 0x154U);
	pd10_mdp_reset(rdma0, false);
	pd10_mdp_reset(rot0, true);
	writel(mout_10c, mm1 + 0x10cU);
	writel(mout_114, mm1 + 0x114U);
	writel(mout_128, mm1 + 0x128U);
	writel(mout_138, mm1 + 0x138U);
	writel(rdma0_con_190, mm1 + 0x190U);
	writel(rdma0_mout_en, mm1 + 0x130U);
	writel(mout_150, mm1 + 0x150U);
	writel(mout_158, mm1 + 0x158U);
	writel(mout_15c, mm1 + 0x15cU);
	writel(prz0_mout_sel, mm1 + 0x168U);
	writel(prz0_mout_con, mm1 + 0x16cU);
	writel(prz0_mout_en, mm1 + 0x160U);
	if (cg0_before & cg0_mask)
		writel(cg0_before & cg0_mask, mm1 + 0x10U);
	if (cg1_before & cg1_mask)
		writel(cg1_before & cg1_mask, mm1 + 0x14U);
	if (cg2_before & cg2_mask)
		writel(cg2_before & cg2_mask, mm1 + 0x18U);

	pd10_vcodec_clk_put(v);
	mutex_unlock(&v->mdp_lock);
	return ret;
}

int pd10_mdp_blit_phys(u32 src_pa, u32 dst_pa, u32 fmt, u32 w, u32 h, u32 src_stride)
{
	struct pd10_vcodec_drv *v;
	int ret = -ENODEV;

	mutex_lock(&pd10_vcodec_active_lock);
	v = pd10_vcodec_active;
	if (v && v->mdp_ready)
		ret = pd10_mdp_run_blit(v, (dma_addr_t)src_pa, 0, 0, (dma_addr_t)dst_pa,
					fmt, w, h, src_stride, w, h, 250U);
	mutex_unlock(&pd10_vcodec_active_lock);
	return ret;
}
EXPORT_SYMBOL_GPL(pd10_mdp_blit_phys);

static void pd10_vcodec_selftest_mdp_brz(struct pd10_vcodec_drv *v,
					 u8 *src_cpu, dma_addr_t src_dma,
					 u8 *tbl_cpu, dma_addr_t tbl_dma)
{
	u8 *dst_cpu = NULL, *rdma_src_cpu = NULL;
	dma_addr_t dst_dma = 0, rdma_src_dma = 0;
	u32 i, pix_nz, p0;
	int rc;

	(void)src_cpu; (void)src_dma; (void)tbl_cpu; (void)tbl_dma;
	if (!v->mdp_ready)
		return;
	dst_cpu = dma_alloc_coherent(v->dev, PD10_M4U_PAGE_SIZE, &dst_dma, GFP_KERNEL);
	rdma_src_cpu = dma_alloc_coherent(v->dev, PD10_M4U_PAGE_SIZE, &rdma_src_dma, GFP_KERNEL);
	if (!dst_cpu || !rdma_src_cpu)
		goto out;

	/* 1. Production I420 -> RGB565 2x scale (16x16 -> 32x32) via pd10_mdp_run_blit(). */
	memset(dst_cpu, 0, PD10_M4U_PAGE_SIZE);
	memset(rdma_src_cpu, 81, 256U);
	memset(rdma_src_cpu + 0x100U, 90, 64U);
	memset(rdma_src_cpu + 0x140U, 240, 64U);
	rc = pd10_mdp_run_blit(v, rdma_src_dma, rdma_src_dma + 0x100U, rdma_src_dma + 0x140U,
			       dst_dma, PD10_VCODEC_FMT_I420, 16U, 16U, 16U, 32U, 32U, 50U);
	for (i = 0U, pix_nz = 0U; i < 2048U; i++)
		if (dst_cpu[i] != 0U)
			pix_nz++;
	p0 = (u32)dst_cpu[0] | ((u32)dst_cpu[1] << 8) | ((u32)dst_cpu[2] << 16) | ((u32)dst_cpu[3] << 24);
	dev_info(v->dev, "VCODEC_MDP_MTX NAME=M19_MDP_I420_2X OK=%u RC=%d PIX_NZ=%u P0=%08x LARB1=%08x\n",
		 (rc == 0 && pix_nz == 2048U), rc, pix_nz, p0,
		 v->mdp_larb1 ? readl(v->mdp_larb1 + PD10_LARB_STAT) : 0U);

	/* 2. XRGB8888 red (0x00ff0000) -> RGB565 with automatic R/B swap calibration for KMS XR24. */
	v->mdp_xr24_con = 0x8000f080U;
	for (i = 0U; i < 256U; i++)
		((u32 *)rdma_src_cpu)[i] = 0x00ff0000U;
	memset(dst_cpu, 0, PD10_M4U_PAGE_SIZE);
	rc = pd10_mdp_run_blit(v, rdma_src_dma, 0, 0, dst_dma,
			       PD10_VCODEC_FMT_XRGB8888, 16U, 16U, 64U, 16U, 16U, 50U);
	p0 = (u32)dst_cpu[0] | ((u32)dst_cpu[1] << 8) | ((u32)dst_cpu[2] << 16) | ((u32)dst_cpu[3] << 24);
	if (rc == 0 && (p0 & 0xffffU) == 0x001fU) {
		v->mdp_xr24_con = 0x8000f280U;
		memset(dst_cpu, 0, PD10_M4U_PAGE_SIZE);
		rc = pd10_mdp_run_blit(v, rdma_src_dma, 0, 0, dst_dma,
				       PD10_VCODEC_FMT_XRGB8888, 16U, 16U, 64U, 16U, 16U, 50U);
		p0 = (u32)dst_cpu[0] | ((u32)dst_cpu[1] << 8) | ((u32)dst_cpu[2] << 16) | ((u32)dst_cpu[3] << 24);
	}
	for (i = 0U, pix_nz = 0U; i < 256U; i++)
		if (((const u16 *)dst_cpu)[i] == 0xf800U)
			pix_nz++;
	dev_info(v->dev, "VCODEC_MDP_MTX NAME=M19_MDP_XR24_RED OK=%u RC=%d CON=%08x PIX_NZ=%u P0=%08x\n",
		 (rc == 0 && pix_nz == 256U && (p0 & 0xffffU) == 0xf800U),
		 rc, v->mdp_xr24_con, pix_nz, p0);
out:
	if (rdma_src_cpu)
		dma_free_coherent(v->dev, PD10_M4U_PAGE_SIZE, rdma_src_cpu, rdma_src_dma);
	if (dst_cpu)
		dma_free_coherent(v->dev, PD10_M4U_PAGE_SIZE, dst_cpu, dst_dma);
}

static void pd10_vcodec_selftest_vdec_alive(struct pd10_vcodec_drv *v)
{
	u32 cg0 = 0, val = 1U;
	int rc;

	if (!v->vdec)
		return;
	if (v->mdp_mm1)
		cg0 = readl(v->mdp_mm1 + 0x00U);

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
}

static void pd10_vcodec_selftest_mfv_fw(struct pd10_vcodec_drv *v)
{
	const struct firmware *fw;
	void __iomem *base = v->vdec;
	dma_addr_t dma;
	void *cpu;
	u32 status = 0, id = 0, reset;
	bool quarantined = false;
	int rc;

	/* The stock address passed to MFV is physical. Do not change LARB routing. */
	if (v->m4u_active || readl(v->larb2 + PD10_LARB_MMU_EN)) {
		rc = -EOPNOTSUPP;
		goto report;
	}
	rc = request_firmware_direct(&fw, PD10_MFV_FW_NAME, v->dev);
	if (rc)
		goto report;
	if (fw->size != PD10_MFV_FW_SIZE ||
	    (crc32_le(~0U, fw->data, fw->size) ^ ~0U) != PD10_MFV_FW_CRC32) {
		rc = -EINVAL;
		goto release_fw;
	}
	/* Keep the original +16 address and leave room for aligned DMA bursts. */
	cpu = dma_alloc_coherent(v->dev, PAGE_ALIGN(PD10_MFV_FW_SIZE), &dma,
				 GFP_KERNEL);
	if (!cpu) {
		rc = -ENOMEM;
		goto release_fw;
	}
	if (atomic_cmpxchg(&mfv_fw_upload_started, 0, 1)) {
		rc = -EALREADY;
		goto free_dma;
	}
	memcpy(cpu, fw->data, fw->size);

	/* Stock h264bsdFilterPicture @ 0x1c788 reads ID before reset. */
	v->mfv_fw_id_before_reset = readl(base + PD10_MFV_FW_ID);
	writel(1, base + PD10_VDEC_GCON_00);
	rc = readl_poll_timeout(base + PD10_VDEC_GCON_00, reset,
				!(reset & BIT(0)), 10, 5000);
	if (rc)
		goto free_dma;
	v->mfv_fw_reset_ok = true;
	v->mfv_fw_id_after_reset = readl(base + PD10_MFV_FW_ID);
	writel(PD10_MFV_FW_DMA_DONE, base + PD10_VDEC_INT_ACK);
	if (readl(base + PD10_VDEC_INT_STA) & PD10_MFV_FW_DMA_DONE) {
		rc = -EIO;
		goto free_dma;
	}
	writel(PD10_MFV_FW_DMA_DONE, base + PD10_MFV_IRQ_ENABLE);
	dma_wmb();
	writel(lower_32_bits(dma + PD10_MFV_FW_HEADER), base + PD10_MFV_FW_DMA_ADDR);
	v->mfv_fw_dma_started = true;
	writel(1, base + PD10_MFV_FW_DMA_START);
	rc = readl_poll_timeout(base + PD10_VDEC_INT_STA, status,
				status & PD10_MFV_FW_DMA_DONE, 10, 50000);
	writel(0, base + PD10_MFV_IRQ_ENABLE);
	if (rc) {
		/* Reset is best effort. DMA quiescence after timeout is unqualified. */
		writel(1, base + PD10_VDEC_GCON_00);
		(void)readl_poll_timeout(base + PD10_VDEC_GCON_00, reset,
					 !(reset & BIT(0)), 10, 5000);
		quarantined = true;
		goto release_fw;
	}
	v->mfv_fw_id_at_dma_done = readl(base + PD10_MFV_FW_ID);
	writel(PD10_MFV_FW_DMA_DONE, base + PD10_VDEC_INT_ACK);
	/* Unlike DMA_DONE, the ID is only a residency observation here. */
	v->mfv_fw_id_result = readl_poll_timeout(base + PD10_MFV_FW_ID, id,
						id == PD10_MFV_H264_ID, 10, 5000);
free_dma:
	dma_free_coherent(v->dev, PAGE_ALIGN(PD10_MFV_FW_SIZE), cpu, dma);
release_fw:
	release_firmware(fw);
report:
	v->mfv_fw_result = rc;
	v->mfv_fw_status = status;
	v->mfv_fw_id = id;
	v->mfv_fw_quarantined = quarantined;
	dev_info(v->dev, "VCODEC_VDEC_MTX NAME=V3_MFV_FW DMA_OK=%u RC=%d STA=%08x RESET_OK=%u DMA_STARTED=%u ID_BEFORE_RESET=%u ID_AFTER_RESET=%u ID_AT_DMA_DONE=%u ID=%u ID_RC=%d DMA_QUARANTINED=%u\n",
		 rc == 0, rc, status, v->mfv_fw_reset_ok, v->mfv_fw_dma_started,
		 v->mfv_fw_id_before_reset, v->mfv_fw_id_after_reset,
		 v->mfv_fw_id_at_dma_done, id, rc ? -ENODATA : v->mfv_fw_id_result,
		 quarantined);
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
				PD10_VCODEC_CAP_CACHE_SYNC |
				(v->mdp_ready ? PD10_VCODEC_CAP_MDP_BLIT : 0U),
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
	case PD10_VCODEC_IOCTL_MDP_BLIT: {
		struct pd10_vcodec_mdp_req req;
		unsigned int sidx, didx;
		dma_addr_t src_dma, dst_dma, u_dma = 0, v_dma = 0;
		u64 src_need, dst_need;
		int ret;

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (!v->mdp_ready)
			return -ENODEV;
		if (!req.src_handle || req.src_handle > PD10_VCODEC_MAX_BUFS ||
		    !req.dst_handle || req.dst_handle > PD10_VCODEC_MAX_BUFS ||
		    req.src_handle == req.dst_handle ||
		    req.dst_fmt != PD10_VCODEC_FMT_RGB565 ||
		    req.src_w < 16U || req.src_w > 1920U || (req.src_w & 1U) ||
		    req.src_h < 16U || req.src_h > 1088U || (req.src_h & 1U) ||
		    req.dst_w < 16U || req.dst_w > 1920U || (req.dst_w & 1U) ||
		    req.dst_h < 16U || req.dst_h > 1088U || (req.dst_h & 1U) ||
		    req.timeout_ms == 0U || req.timeout_ms > PD10_VCODEC_MAX_TMO_MS)
			return -EINVAL;
		dst_need = (u64)req.dst_w * (u64)req.dst_h * 2ULL;
		if (req.src_fmt == PD10_VCODEC_FMT_RGB565) {
			if (req.src_stride < req.src_w * 2U)
				return -EINVAL;
			src_need = (u64)req.src_stride * (u64)req.src_h;
		} else if (req.src_fmt == PD10_VCODEC_FMT_XRGB8888) {
			if (req.src_stride < req.src_w * 4U)
				return -EINVAL;
			src_need = (u64)req.src_stride * (u64)req.src_h;
		} else if (req.src_fmt == PD10_VCODEC_FMT_I420) {
			u64 uv_sz = ((u64)req.src_w * (u64)req.src_h) / 4ULL;

			if (req.src_stride < req.src_w)
				return -EINVAL;
			src_need = (u64)req.src_stride * (u64)req.src_h;
			if ((u64)req.u_offset + uv_sz > src_need)
				src_need = (u64)req.u_offset + uv_sz;
			if ((u64)req.v_offset + uv_sz > src_need)
				src_need = (u64)req.v_offset + uv_sz;
		} else {
			return -EINVAL;
		}
		sidx = req.src_handle - 1U;
		didx = req.dst_handle - 1U;
		if (mutex_lock_interruptible(&v->buf_lock))
			return -ERESTARTSYS;
		if (!v->bufs[sidx].in_use || v->bufs[sidx].owner != filp ||
		    !v->bufs[didx].in_use || v->bufs[didx].owner != filp ||
		    src_need > v->bufs[sidx].size || dst_need > v->bufs[didx].size) {
			mutex_unlock(&v->buf_lock);
			return -EINVAL;
		}
		if (v->bufs[sidx].busy || v->bufs[didx].busy) {
			mutex_unlock(&v->buf_lock);
			return -EBUSY;
		}
		v->bufs[sidx].busy = true;
		v->bufs[didx].busy = true;
		src_dma = v->bufs[sidx].dma;
		dst_dma = v->bufs[didx].dma;
		if (req.src_fmt == PD10_VCODEC_FMT_I420) {
			u_dma = src_dma + req.u_offset;
			v_dma = src_dma + req.v_offset;
		}
		mutex_unlock(&v->buf_lock);

		ret = pd10_mdp_run_blit(v, src_dma, u_dma, v_dma, dst_dma,
					req.src_fmt, req.src_w, req.src_h, req.src_stride,
					req.dst_w, req.dst_h, req.timeout_ms);

		mutex_lock(&v->buf_lock);
		v->bufs[sidx].busy = false;
		v->bufs[didx].busy = false;
		mutex_unlock(&v->buf_lock);
		return ret;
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

static ssize_t mfv_report_show(struct device *dev, struct device_attribute *attr,
			       char *buf)
{
	struct pd10_vcodec_drv *v = dev_get_drvdata(dev);
	bool dma_done = mfv_firmware_test && v->mfv_fw_result == 0 &&
			(v->mfv_fw_status & PD10_MFV_FW_DMA_DONE);
	bool id_verified = dma_done && v->mfv_fw_id_result == 0;
	const char *fw_result = !mfv_firmware_test ? "SKIP" : !dma_done ? "FAIL" :
				id_verified ? "PASS" : "UNVERIFIED";

	return sysfs_emit(buf,
		"MFV_REPORT=2\nFW_REQUESTED=%u CLK_OK=%u FW_RESULT=%s RC=%d STA=%08x ID=%u DMA_QUARANTINED=%u\n"
		"DMA_DONE=%u DMA_STARTED=%u RESET_OK=%u ID_CHECKED=%u ID_VERIFIED=%u ID_RC=%d ID_BEFORE_RESET=%u ID_AFTER_RESET=%u ID_AT_DMA_DONE=%u\n"
		"DBK_SUBMITTED=0 DBK_CAPABLE=0 MB_RECORD_B=272 MB_PADDING_RECORDS=8 WORK_STOCK_B=15360\n",
		mfv_firmware_test, v->clk_ok, fw_result,
		v->mfv_fw_result, v->mfv_fw_status, v->mfv_fw_id, v->mfv_fw_quarantined,
		dma_done, v->mfv_fw_dma_started, v->mfv_fw_reset_ok, dma_done, id_verified,
		dma_done ? v->mfv_fw_id_result : -ENODATA,
		v->mfv_fw_id_before_reset, v->mfv_fw_id_after_reset, v->mfv_fw_id_at_dma_done);
}
static DEVICE_ATTR_RO(mfv_report);

static struct attribute *pd10_vcodec_attrs[] = {
	&dev_attr_mfv_report.attr,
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
	mutex_init(&v->mdp_lock);
	v->mdp_xr24_con = 0x8000f080U;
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

	v->mdp_mm1 = devm_ioremap(dev, PD10_MMSYS1_CFG_BASE, 0x1000U);
	v->mdp_larb1 = devm_ioremap(dev, PD10_SMI_LARB1_BASE, 0x1000U);
	v->mdp_rdma0 = devm_ioremap(dev, PD10_RDMA0_BASE, 0x1000U);
	v->mdp_prz0 = devm_ioremap(dev, PD10_PRZ0_BASE, 0x1000U);
	v->mdp_rot0 = devm_ioremap(dev, PD10_RGB_ROT0_BASE, 0x1000U);
	v->mdp_ready = (v->mdp_mm1 && v->mdp_rdma0 && v->mdp_prz0 && v->mdp_rot0);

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
		if (mfv_firmware_test)
			pd10_vcodec_selftest_mfv_fw(v);
		pd10_vcodec_clk_put(v);
	} else if (mfv_firmware_test) {
		v->mfv_fw_result = ret;
		dev_info(dev, "VCODEC_VDEC_MTX NAME=V3_MFV_FW DMA_OK=0 RC=%d CLK_OK=0\n", ret);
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
	mutex_lock(&pd10_vcodec_active_lock);
	pd10_vcodec_active = v;
	mutex_unlock(&pd10_vcodec_active_lock);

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
	mutex_lock(&pd10_vcodec_active_lock);
	if (pd10_vcodec_active == v)
		pd10_vcodec_active = NULL;
	mutex_unlock(&pd10_vcodec_active_lock);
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
