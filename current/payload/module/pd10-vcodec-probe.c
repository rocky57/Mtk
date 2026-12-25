// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 / PD10 Vcodec Stage-2b probe + /dev/pd10-vcodec misc device (opt-in via PD10_VCODEC_PROBE=1).
 * Enables stock MM1/MM2/LARB2 clocks (64,65,66,162,68,69,134), reads passive
 * VDEC/VENC/LARB2/M4U registers (zero MMIO writes), verifies SPI 81/82/79 LEVEL_LOW
 * IRQ registration without spurious storms, and exposes /dev/pd10-vcodec in physical
 * DMA bypass mode (MMU_EN=0) with per-fd lock/buffer cleanup on close().
 */
#include <linux/atomic.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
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

#define PD10_VCODEC_MAX_BUFS   16U
#define PD10_VCODEC_MAX_BUF_SZ (4U * 1024U * 1024U)
#define PD10_VCODEC_MAX_TMO_MS 5000U
#define PD10_VCODEC_NCLKS      12U

struct pd10_vcodec_buf {
	bool in_use;
	struct file *owner;
	void *cpu;
	dma_addr_t dma;
	u32 size;
	u32 iova;
};

struct pd10_vcodec_slot {
	struct mutex lock;
	struct file *owner;
	wait_queue_head_t wq;
	atomic_t irq_seq;
	atomic_t irq_hits;
	u32 last_status;
};

struct pd10_vcodec_probe {
	struct device *dev;
	struct miscdevice misc;
	void __iomem *vdec;
	void __iomem *venc;
	void __iomem *larb2;
	void __iomem *larb0;
	void __iomem *jpg_dma;
	void __iomem *jpg_codec;
	struct clk_bulk_data clks[PD10_VCODEC_NCLKS];
	struct mutex clk_lock;
	unsigned int clk_users;

	u32 vdec_00, vdec_04, vdec_0c, vdec_10;
	u32 venc_00, venc_6c, venc_78;
	u32 larb2_stat, larb2_con, larb2_70, larb2_74, larb2_mmu;
	u32 larb0_stat, larb0_con, larb0_70, larb0_74, larb0_mmu;
	u32 larb0_m4u_pt, larb0_m4u_ctrl, larb0_m4u_int_ctl;
	u32 jpg_dma_00, jpg_dma_04, jpg_dma_08, jpg_dma_0c;
	u32 jpg_00, jpg_04, jpg_90, jpg_94, jpg_100, jpg_104, jpg_270, jpg_274;
	u32 m4u_pt, m4u_ctrl, m4u_ivrp, m4u_int_ctl, m4u_fault;
	int vdec_irq, venc_irq, m4u_irq, jpeg_irq;
	int vdec_irq_ret, venc_irq_ret, m4u_irq_ret, jpeg_irq_ret;
	atomic_t vdec_spurious, venc_spurious, m4u_spurious, jpeg_spurious;
	bool clk_ok, larb2_present, m4u_present;
	bool larb0_present, jpg_dma_present, jpg_codec_present;
	bool vdec_irq_ok, venc_irq_ok, m4u_irq_ok, jpeg_irq_ok;
	bool m4u_pt_ok, jpeg_parse_ok, dev_registered;
	bool mtx_ok[5];

	struct pd10_vcodec_slot slots[PD10_VCODEC_SLOT_COUNT];
	struct mutex buf_lock;
	struct pd10_vcodec_buf bufs[PD10_VCODEC_MAX_BUFS];
};

static int pd10_vcodec_clk_get(struct pd10_vcodec_probe *s)
{
	int ret = 0;

	mutex_lock(&s->clk_lock);
	if (s->clk_users == 0U) {
		ret = clk_bulk_prepare_enable(PD10_VCODEC_NCLKS, s->clks);
		if (ret) {
			mutex_unlock(&s->clk_lock);
			return ret;
		}
	}
	s->clk_users++;
	mutex_unlock(&s->clk_lock);
	return 0;
}

static void pd10_vcodec_clk_put(struct pd10_vcodec_probe *s)
{
	mutex_lock(&s->clk_lock);
	if (s->clk_users > 0U) {
		s->clk_users--;
		if (s->clk_users == 0U)
			clk_bulk_disable_unprepare(PD10_VCODEC_NCLKS, s->clks);
	}
	mutex_unlock(&s->clk_lock);
}

static irqreturn_t pd10_vdec_irq_handler(int irq, void *dev_id)
{
	struct pd10_vcodec_probe *s = dev_id;

	atomic_inc(&s->vdec_spurious);
	disable_irq_nosync(irq);
	return IRQ_HANDLED;
}

static irqreturn_t pd10_venc_irq_handler(int irq, void *dev_id)
{
	struct pd10_vcodec_probe *s = dev_id;

	atomic_inc(&s->venc_spurious);
	disable_irq_nosync(irq);
	return IRQ_HANDLED;
}

static irqreturn_t pd10_m4u_irq_handler(int irq, void *dev_id)
{
	struct pd10_vcodec_probe *s = dev_id;

	atomic_inc(&s->m4u_spurious);
	disable_irq_nosync(irq);
	return IRQ_HANDLED;
}

static irqreturn_t pd10_jpeg_irq_handler(int irq, void *dev_id)
{
	struct pd10_vcodec_probe *s = dev_id;

	atomic_inc(&s->jpeg_spurious);
	disable_irq_nosync(irq);
	return IRQ_HANDLED;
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

static bool pd10_vcodec_selftest_jpeg_parse(void)
{
	static const u8 sample_sof0[] = {
		0xff, 0xd8,
		0xff, 0xc0, 0x00, 0x11, 0x08, 0x00, 0x30, 0x00, 0x40, 0x03,
		0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01,
		0xff, 0xd9,
	};
	struct pd10_jpeg_geom g;

	return pd10_jpeg_header_parse(sample_sof0, sizeof(sample_sof0), &g) == 0 &&
	       g.format == PD10_JPEG_FMT_YUV420 && g.width == 64U && g.height == 48U &&
	       g.total_mcu == 12U && g.y_buf_bytes == 3072U && g.uv_buf_bytes == 768U;
}

static int pd10_vcodec_open(struct inode *inode, struct file *filp)
{
	struct pd10_vcodec_probe *s = container_of(filp->private_data,
						   struct pd10_vcodec_probe, misc);

	filp->private_data = s;
	return 0;
}

static void pd10_vcodec_free_buf_locked(struct pd10_vcodec_probe *s, unsigned int idx)
{
	struct pd10_vcodec_buf *b = &s->bufs[idx];

	if (!b->in_use)
		return;
	if (b->cpu)
		dma_free_coherent(s->dev, b->size, b->cpu, b->dma);
	memset(b, 0, sizeof(*b));
}

static int pd10_vcodec_release(struct inode *inode, struct file *filp)
{
	struct pd10_vcodec_probe *s = filp->private_data;
	unsigned int i;

	for (i = 0; i < PD10_VCODEC_SLOT_COUNT; i++) {
		struct pd10_vcodec_slot *sl = &s->slots[i];

		mutex_lock(&sl->lock);
		if (sl->owner == filp) {
			WRITE_ONCE(sl->owner, NULL);
			pd10_vcodec_clk_put(s);
		}
		mutex_unlock(&sl->lock);
	}
	mutex_lock(&s->buf_lock);
	for (i = 0; i < PD10_VCODEC_MAX_BUFS; i++) {
		if (s->bufs[i].in_use && s->bufs[i].owner == filp)
			pd10_vcodec_free_buf_locked(s, i);
	}
	mutex_unlock(&s->buf_lock);
	return 0;
}

static long pd10_vcodec_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	struct pd10_vcodec_probe *s = filp->private_data;

	switch (cmd) {
	case PD10_VCODEC_IOCTL_INFO: {
		struct pd10_vcodec_info info = {
			.abi_version = PD10_VCODEC_ABI_VERSION,
			.caps = (s->vdec ? PD10_VCODEC_CAP_VDEC_MMIO : 0U) |
				(s->venc ? PD10_VCODEC_CAP_VENC_MMIO : 0U) |
				(s->m4u_present ? PD10_VCODEC_CAP_LARB2_M4U : 0U) |
				PD10_VCODEC_CAP_JPEG_PARSE,
			.m4u_aperture_bytes = 0U,
			.m4u_mapped_pages = 0U,
			.vdec_irq_hits = (u32)atomic_read(&s->slots[PD10_VCODEC_SLOT_VDEC].irq_hits),
			.venc_irq_hits = (u32)atomic_read(&s->slots[PD10_VCODEC_SLOT_VENC].irq_hits),
			.m4u_fault_hits = (u32)atomic_read(&s->m4u_spurious),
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
		sl = &s->slots[req.slot];
		if (mutex_lock_interruptible(&sl->lock))
			return -ERESTARTSYS;
		if (sl->owner && sl->owner != filp) {
			mutex_unlock(&sl->lock);
			return -EBUSY;
		}
		if (!sl->owner) {
			ret = pd10_vcodec_clk_get(s);
			if (ret) {
				mutex_unlock(&sl->lock);
				return ret;
			}
			WRITE_ONCE(sl->owner, filp);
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
		sl = &s->slots[req.slot];
		if (mutex_lock_interruptible(&sl->lock))
			return -ERESTARTSYS;
		if (sl->owner != filp) {
			mutex_unlock(&sl->lock);
			return -EPERM;
		}
		WRITE_ONCE(sl->owner, NULL);
		pd10_vcodec_clk_put(s);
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
		sl = &s->slots[req.slot];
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

		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (!req.size || (req.size & (PD10_M4U_PAGE_SIZE - 1U)) != 0U ||
		    req.size > PD10_VCODEC_MAX_BUF_SZ || req.flags != 0U)
			return -EINVAL;
		if (mutex_lock_interruptible(&s->buf_lock))
			return -ERESTARTSYS;
		for (idx = 0; idx < PD10_VCODEC_MAX_BUFS; idx++) {
			if (!s->bufs[idx].in_use)
				break;
		}
		if (idx == PD10_VCODEC_MAX_BUFS) {
			mutex_unlock(&s->buf_lock);
			return -ENOSPC;
		}
		cpu = dma_alloc_coherent(s->dev, req.size, &dma, GFP_KERNEL);
		if (!cpu) {
			mutex_unlock(&s->buf_lock);
			return -ENOMEM;
		}
		iova = lower_32_bits(dma);
		s->bufs[idx] = (struct pd10_vcodec_buf){
			.in_use = true,
			.owner = filp,
			.cpu = cpu,
			.dma = dma,
			.size = req.size,
			.iova = iova,
		};
		req.handle = idx + 1U;
		req.iova = iova;
		if (copy_to_user((void __user *)arg, &req, sizeof(req))) {
			pd10_vcodec_free_buf_locked(s, idx);
			mutex_unlock(&s->buf_lock);
			return -EFAULT;
		}
		mutex_unlock(&s->buf_lock);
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
		if (mutex_lock_interruptible(&s->buf_lock))
			return -ERESTARTSYS;
		if (!s->bufs[idx].in_use || s->bufs[idx].owner != filp) {
			mutex_unlock(&s->buf_lock);
			return -ENOENT;
		}
		pd10_vcodec_free_buf_locked(s, idx);
		mutex_unlock(&s->buf_lock);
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
	.unlocked_ioctl = pd10_vcodec_ioctl,
};

static ssize_t vcodec_info_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct pd10_vcodec_probe *s = dev_get_drvdata(dev);

	return sysfs_emit(buf,
		"VCODEC_PROBE=3B CLK_OK=%u VDEC=%08x/%08x/%08x/%08x VENC=%08x/%08x/%08x LARB2_PRESENT=%u LARB2=%08x/%08x/%08x/%08x/%08x M4U=%08x/%08x/%08x/%08x/%08x LARB0_PRESENT=%u LARB0=%08x/%08x/%08x/%08x/%08x LARB0_M4U=%08x/%08x/%08x JPG_DMA_PRESENT=%u JPG_DMA=%08x/%08x/%08x/%08x JPG_CODEC_PRESENT=%u JPG_CODEC=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x IRQ=%d/%d/%d/%d VDEC_IRQ_OK=%u VENC_IRQ_OK=%u M4U_IRQ_OK=%u JPEG_IRQ_OK=%u IRQ_RET=%d/%d/%d/%d SPUR=%d/%d/%d/%d M4U_PT_OK=%u JPEG_PARSE_OK=%u VCODEC_DEV=%u\n",
		s->clk_ok, s->vdec_00, s->vdec_04, s->vdec_0c, s->vdec_10,
		s->venc_00, s->venc_6c, s->venc_78,
		s->larb2_present, s->larb2_stat, s->larb2_con, s->larb2_70, s->larb2_74, s->larb2_mmu,
		s->m4u_pt, s->m4u_ctrl, s->m4u_ivrp, s->m4u_int_ctl, s->m4u_fault,
		s->larb0_present, s->larb0_stat, s->larb0_con, s->larb0_70, s->larb0_74, s->larb0_mmu,
		s->larb0_m4u_pt, s->larb0_m4u_ctrl, s->larb0_m4u_int_ctl,
		s->jpg_dma_present, s->jpg_dma_00, s->jpg_dma_04, s->jpg_dma_08, s->jpg_dma_0c,
		s->jpg_codec_present, s->jpg_00, s->jpg_04, s->jpg_90, s->jpg_94,
		s->jpg_100, s->jpg_104, s->jpg_270, s->jpg_274,
		s->vdec_irq, s->venc_irq, s->m4u_irq, s->jpeg_irq,
		s->vdec_irq_ok, s->venc_irq_ok, s->m4u_irq_ok, s->jpeg_irq_ok,
		s->vdec_irq_ret, s->venc_irq_ret, s->m4u_irq_ret, s->jpeg_irq_ret,
		atomic_read(&s->vdec_spurious), atomic_read(&s->venc_spurious),
		atomic_read(&s->m4u_spurious), atomic_read(&s->jpeg_spurious),
		s->m4u_pt_ok, s->jpeg_parse_ok, s->dev_registered);
}
static DEVICE_ATTR_RO(vcodec_info);

static struct attribute *pd10_vcodec_attrs[] = {
	&dev_attr_vcodec_info.attr,
	NULL,
};
static const struct attribute_group pd10_vcodec_group = {
	.attrs = pd10_vcodec_attrs,
};

static int pd10_vcodec_probe_fn(struct platform_device *pdev)
{
	static const char * const clk_names[PD10_VCODEC_NCLKS] = {
		"vbuf", "vdec", "venc", "gdc-share", "larb2-260m", "larb2-emi", "larb2",
		"jpeg-dma", "jpeg-dec", "jpeg-enc", "larb0-emi", "larb0-lcd",
	};
	struct device *dev = &pdev->dev;
	struct pd10_vcodec_probe *s;
	struct resource *larb2_res, *larb0_res, *jpg_dma_res, *jpg_codec_res;
	unsigned int i;
	int ret;

	if (!of_machine_is_compatible("yecon,pd10"))
		return -ENODEV;

	s = devm_kzalloc(dev, sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;
	s->dev = dev;
	mutex_init(&s->clk_lock);
	mutex_init(&s->buf_lock);
	for (i = 0; i < PD10_VCODEC_SLOT_COUNT; i++) {
		mutex_init(&s->slots[i].lock);
		init_waitqueue_head(&s->slots[i].wq);
	}
	for (i = 0; i < PD10_VCODEC_NCLKS; i++)
		s->clks[i].id = clk_names[i];

	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
	if (ret)
		return ret;

	s->vdec = devm_platform_ioremap_resource_byname(pdev, "vdec");
	if (IS_ERR(s->vdec))
		return PTR_ERR(s->vdec);
	s->venc = devm_platform_ioremap_resource_byname(pdev, "venc");
	if (IS_ERR(s->venc))
		return PTR_ERR(s->venc);

	larb2_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-larb2");
	if (larb2_res) {
		s->larb2 = devm_ioremap(dev, larb2_res->start, resource_size(larb2_res));
		if (s->larb2) {
			s->larb2_present = true;
			s->m4u_present = (resource_size(larb2_res) >= 0x1000);
		}
	}
	larb0_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-larb0");
	if (larb0_res) {
		s->larb0 = devm_ioremap(dev, larb0_res->start, resource_size(larb0_res));
		if (s->larb0)
			s->larb0_present = true;
	}
	jpg_dma_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "jpeg-dma");
	if (jpg_dma_res) {
		s->jpg_dma = devm_ioremap(dev, jpg_dma_res->start, resource_size(jpg_dma_res));
		if (s->jpg_dma)
			s->jpg_dma_present = true;
	}
	jpg_codec_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "jpeg-codec");
	if (jpg_codec_res) {
		s->jpg_codec = devm_ioremap(dev, jpg_codec_res->start, resource_size(jpg_codec_res));
		if (s->jpg_codec)
			s->jpg_codec_present = true;
	}

	s->vdec_irq = platform_get_irq_optional(pdev, 0);
	s->venc_irq = platform_get_irq_optional(pdev, 1);
	s->m4u_irq = platform_get_irq_optional(pdev, 2);
	s->jpeg_irq = platform_get_irq_optional(pdev, 3);

	ret = devm_clk_bulk_get(dev, PD10_VCODEC_NCLKS, s->clks);
	if (ret) {
		dev_warn(dev, "Vcodec clocks unavailable: %d\n", ret);
		return ret;
	}

	ret = clk_bulk_prepare_enable(PD10_VCODEC_NCLKS, s->clks);
	if (ret) {
		dev_warn(dev, "Vcodec clock enable failed: %d\n", ret);
		return ret;
	}
	s->clk_ok = true;

	s->vdec_00 = readl(s->vdec + PD10_VDEC_GCON_00);
	s->vdec_04 = readl(s->vdec + PD10_VDEC_GCON_04);
	s->vdec_0c = readl(s->vdec + PD10_VDEC_INT_STA);
	s->vdec_10 = readl(s->vdec + PD10_VDEC_INT_ACK);
	s->venc_00 = readl(s->venc + PD10_VENC_CTRL_00);
	s->venc_6c = readl(s->venc + PD10_VENC_STA_6C);
	s->venc_78 = readl(s->venc + PD10_VENC_INT_STA);
	if (s->larb2) {
		s->larb2_stat = readl(s->larb2 + PD10_LARB_STAT);
		s->larb2_con = readl(s->larb2 + PD10_LARB_CON);
		s->larb2_70 = readl(s->larb2 + PD10_LARB_OSTD_EN);
		s->larb2_74 = readl(s->larb2 + PD10_LARB_BWL_EN);
		s->larb2_mmu = readl(s->larb2 + PD10_LARB_MMU_EN);
		if (s->m4u_present) {
			s->m4u_pt = readl(s->larb2 + PD10_M4U_PT_BASE);
			s->m4u_ctrl = readl(s->larb2 + PD10_M4U_CTRL);
			s->m4u_ivrp = readl(s->larb2 + PD10_M4U_IVRP_PADDR);
			s->m4u_int_ctl = readl(s->larb2 + PD10_M4U_INT_CONTROL);
			s->m4u_fault = readl(s->larb2 + PD10_M4U_FAULT_ST);
		}
	}
	if (s->larb0) {
		s->larb0_stat = readl(s->larb0 + PD10_LARB_STAT);
		s->larb0_con = readl(s->larb0 + PD10_LARB_CON);
		s->larb0_70 = readl(s->larb0 + PD10_LARB_OSTD_EN);
		s->larb0_74 = readl(s->larb0 + PD10_LARB_BWL_EN);
		s->larb0_mmu = readl(s->larb0 + PD10_LARB_MMU_EN);
		s->larb0_m4u_pt = readl(s->larb0 + PD10_M4U_PT_BASE);
		s->larb0_m4u_ctrl = readl(s->larb0 + PD10_M4U_CTRL);
		s->larb0_m4u_int_ctl = readl(s->larb0 + PD10_M4U_INT_CONTROL);
	}
	if (s->jpg_dma) {
		s->jpg_dma_00 = readl(s->jpg_dma + 0x0000U);
		s->jpg_dma_04 = readl(s->jpg_dma + 0x0004U);
		s->jpg_dma_08 = readl(s->jpg_dma + 0x0008U);
		s->jpg_dma_0c = readl(s->jpg_dma + 0x000cU);
	}
	if (s->jpg_codec) {
		s->jpg_00 = readl(s->jpg_codec + 0x0000U);
		s->jpg_04 = readl(s->jpg_codec + 0x0004U);
		s->jpg_90 = readl(s->jpg_codec + 0x0090U);
		s->jpg_94 = readl(s->jpg_codec + 0x0094U);
		s->jpg_100 = readl(s->jpg_codec + 0x0100U);
		s->jpg_104 = readl(s->jpg_codec + 0x0104U);
		s->jpg_270 = readl(s->jpg_codec + 0x0270U);
		s->jpg_274 = readl(s->jpg_codec + 0x0274U);
	}

	if (s->vdec_irq > 0) {
		s->vdec_irq_ret = request_irq(s->vdec_irq, pd10_vdec_irq_handler,
					      IRQF_TRIGGER_LOW, "pd10-vdec-probe", s);
		s->vdec_irq_ok = (s->vdec_irq_ret == 0);
	}
	if (s->venc_irq > 0) {
		s->venc_irq_ret = request_irq(s->venc_irq, pd10_venc_irq_handler,
					      IRQF_TRIGGER_LOW, "pd10-venc-probe", s);
		s->venc_irq_ok = (s->venc_irq_ret == 0);
	}
	if (s->m4u_irq > 0) {
		s->m4u_irq_ret = request_irq(s->m4u_irq, pd10_m4u_irq_handler,
					     IRQF_TRIGGER_HIGH, "pd10-m4u-probe", s);
		s->m4u_irq_ok = (s->m4u_irq_ret == 0);
	}
	if (s->jpeg_irq > 0) {
		s->jpeg_irq_ret = request_irq(s->jpeg_irq, pd10_jpeg_irq_handler,
					      IRQF_TRIGGER_LOW, "pd10-jpeg-probe", s);
		s->jpeg_irq_ok = (s->jpeg_irq_ret == 0);
	}
	if (s->vdec_irq_ok || s->venc_irq_ok || s->m4u_irq_ok || s->jpeg_irq_ok)
		usleep_range(2000, 2500);
	if (s->jpeg_irq_ok)
		free_irq(s->jpeg_irq, s);
	if (s->m4u_irq_ok)
		free_irq(s->m4u_irq, s);
	if (s->venc_irq_ok)
		free_irq(s->venc_irq, s);
	if (s->vdec_irq_ok)
		free_irq(s->vdec_irq, s);

	clk_bulk_disable_unprepare(PD10_VCODEC_NCLKS, s->clks);

	s->m4u_pt_ok = pd10_vcodec_selftest_m4u_pt(dev);
	s->jpeg_parse_ok = pd10_vcodec_selftest_jpeg_parse();

	s->mtx_ok[0] = s->clk_ok && s->larb0_present && s->larb2_present;
	s->mtx_ok[1] = s->jpg_dma_present && s->jpg_codec_present;
	s->mtx_ok[2] = (s->vdec != NULL) && (s->venc != NULL);
	s->mtx_ok[3] = s->vdec_irq_ok && s->venc_irq_ok && s->m4u_irq_ok && s->jpeg_irq_ok &&
		       atomic_read(&s->vdec_spurious) == 0 && atomic_read(&s->venc_spurious) == 0 &&
		       atomic_read(&s->m4u_spurious) == 0 && atomic_read(&s->jpeg_spurious) == 0;
	s->mtx_ok[4] = s->m4u_pt_ok && s->jpeg_parse_ok;

	dev_info(dev, "VCODEC_MTX NAME=T1_CLK_LARB OK=%u CLK=%u LARB0=%u(%08x/%08x) LARB2=%u(%08x/%08x)\n",
		 s->mtx_ok[0], s->clk_ok, s->larb0_present, s->larb0_stat, s->larb0_mmu,
		 s->larb2_present, s->larb2_stat, s->larb2_mmu);
	dev_info(dev, "VCODEC_MTX NAME=T2_JPG_MMIO OK=%u DMA=%u(%08x/%08x/%08x/%08x) CODEC=%u(%08x/%08x/%08x/%08x)\n",
		 s->mtx_ok[1], s->jpg_dma_present, s->jpg_dma_00, s->jpg_dma_04, s->jpg_dma_08, s->jpg_dma_0c,
		 s->jpg_codec_present, s->jpg_00, s->jpg_90, s->jpg_100, s->jpg_274);
	dev_info(dev, "VCODEC_MTX NAME=T3_VDEC_VENC OK=%u VDEC=%08x/%08x/%08x/%08x VENC=%08x/%08x/%08x\n",
		 s->mtx_ok[2], s->vdec_00, s->vdec_04, s->vdec_0c, s->vdec_10,
		 s->venc_00, s->venc_6c, s->venc_78);
	dev_info(dev, "VCODEC_MTX NAME=T4_IRQ_CLEAN OK=%u IRQ=%d/%d/%d/%d OK=%u/%u/%u/%u SPUR=%d/%d/%d/%d\n",
		 s->mtx_ok[3], s->vdec_irq, s->venc_irq, s->m4u_irq, s->jpeg_irq,
		 s->vdec_irq_ok, s->venc_irq_ok, s->m4u_irq_ok, s->jpeg_irq_ok,
		 atomic_read(&s->vdec_spurious), atomic_read(&s->venc_spurious),
		 atomic_read(&s->m4u_spurious), atomic_read(&s->jpeg_spurious));
	dev_info(dev, "VCODEC_MTX NAME=T5_M4U_JPEG_SW OK=%u M4U_PT=%u JPEG_PARSE=%u\n",
		 s->mtx_ok[4], s->m4u_pt_ok, s->jpeg_parse_ok);

	s->misc.minor = MISC_DYNAMIC_MINOR;
	s->misc.name = "pd10-vcodec";
	s->misc.fops = &pd10_vcodec_fops;
	ret = misc_register(&s->misc);
	if (ret)
		dev_warn(dev, "Vcodec /dev/pd10-vcodec unavailable: %d\n", ret);
	else
		s->dev_registered = true;

	dev_info(dev,
		 "Vcodec probe 3B: clk=%u LARB0=%u(%08x/%08x) JPG_DMA=%u(%08x/%08x) JPG_CODEC=%u(%08x/%08x/%08x/%08x) OK=%u/%u/%u/%u SPUR=%d/%d/%d/%d PT=%u JPG=%u DEV=%u\n",
		 s->clk_ok, s->larb0_present, s->larb0_stat, s->larb0_mmu,
		 s->jpg_dma_present, s->jpg_dma_00, s->jpg_dma_04,
		 s->jpg_codec_present, s->jpg_00, s->jpg_90, s->jpg_100, s->jpg_274,
		 s->vdec_irq_ok, s->venc_irq_ok, s->m4u_irq_ok, s->jpeg_irq_ok,
		 atomic_read(&s->vdec_spurious), atomic_read(&s->venc_spurious),
		 atomic_read(&s->m4u_spurious), atomic_read(&s->jpeg_spurious),
		 s->m4u_pt_ok, s->jpeg_parse_ok, s->dev_registered);

	platform_set_drvdata(pdev, s);
	ret = devm_device_add_group(dev, &pd10_vcodec_group);
	if (ret)
		dev_warn(dev, "Vcodec probe sysfs unavailable: %d\n", ret);

	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 11, 0)
static void pd10_vcodec_probe_remove(struct platform_device *pdev)
{
	struct pd10_vcodec_probe *s = platform_get_drvdata(pdev);

	if (s && s->dev_registered)
		misc_deregister(&s->misc);
}
#else
static int pd10_vcodec_probe_remove(struct platform_device *pdev)
{
	struct pd10_vcodec_probe *s = platform_get_drvdata(pdev);

	if (s && s->dev_registered)
		misc_deregister(&s->misc);
	return 0;
}
#endif

static const struct of_device_id pd10_vcodec_probe_ids[] = {
	{ .compatible = "yecon,pd10-vcodec-probe" },
	{ }
};
MODULE_DEVICE_TABLE(of, pd10_vcodec_probe_ids);

static struct platform_driver pd10_vcodec_probe_drv = {
	.probe = pd10_vcodec_probe_fn,
	.remove = pd10_vcodec_probe_remove,
	.driver = {
		.name = "pd10-vcodec-probe",
		.of_match_table = pd10_vcodec_probe_ids,
	},
};
module_platform_driver(pd10_vcodec_probe_drv);
MODULE_LICENSE("GPL");
