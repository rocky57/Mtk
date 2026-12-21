// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 / PD10 Vcodec + LARB2 M4U + HW-JPEG skeleton driver (DORMANT).
 *
 * NOT wired into Kbuild, unified.dts, prepare.py, or init until Stage-2a
 * hardware probe confirms clean IRQ polarity and LARB2 clock behavior on PD10.
 *
 * Architecture:
 * - Strictly owns /dev/pd10-vcodec misc char device with per-fd ownership tracking
 *   so crashed clients release HW locks and DMA buffers automatically on close().
 * - Default mode is physical DMA bypass (LARB2 MMU_EN == 0); M4U translation
 *   remains locked OFF unless explicitly opted in via DT ("yecon,m4u-enable")
 *   and verified PTE descriptor flags ("mediatek,pte-flags").
 * - Never touches shared SMI_LARB3 (G2D/SGX/Audio).
 */
#include <linux/atomic.h>
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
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

#define PD10_VCODEC_MAX_BUFS    16U
#define PD10_VCODEC_MAX_BUF_SZ  (4U * 1024U * 1024U)
#define PD10_VCODEC_MAX_TMO_MS  5000U

struct pd10_vcodec_buf {
	bool in_use;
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
	u32 last_status;
	int irq;
	bool irq_registered;
	bool irq_enabled;
};

struct pd10_vcodec_drv {
	struct device *dev;
	struct miscdevice misc;
	void __iomem *vdec;
	void __iomem *venc;
	void __iomem *larb2;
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
	u32 m4u_old_pt;
	u32 m4u_mapped_pages;
	u32 m4u_next_iova;
	int m4u_irq;
	bool m4u_irq_registered;
	atomic_t m4u_fault_hits;

	struct mutex buf_lock;
	struct pd10_vcodec_buf bufs[PD10_VCODEC_MAX_BUFS];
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

	if (!READ_ONCE(sl->owner)) {
		disable_irq_nosync(irq);
		return IRQ_HANDLED;
	}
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

	if (!READ_ONCE(sl->owner)) {
		disable_irq_nosync(irq);
		return IRQ_HANDLED;
	}
	sta = readl(v->venc + PD10_VENC_INT_STA);
	WRITE_ONCE(sl->last_status, sta);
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
				PD10_VCODEC_CAP_JPEG_PARSE,
			.m4u_aperture_bytes = v->m4u_pt_cpu ? (u32)PD10_M4U_DEFAULT_APERTURE : 0U,
			.m4u_mapped_pages = v->m4u_mapped_pages,
			.vdec_irq_hits = (u32)atomic_read(&v->slots[PD10_VCODEC_SLOT_VDEC].irq_hits),
			.venc_irq_hits = (u32)atomic_read(&v->slots[PD10_VCODEC_SLOT_VENC].irq_hits),
			.m4u_fault_hits = (u32)atomic_read(&v->m4u_fault_hits),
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
		cpu = dma_alloc_coherent(v->dev, req.size, &dma, GFP_KERNEL);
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
		pd10_vcodec_free_buf_locked(v, idx);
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
	.unlocked_ioctl = pd10_vcodec_ioctl,
};

static int pd10_vcodec_drv_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct pd10_vcodec_drv *v;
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
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-common");
	if (res)
		v->smi_common = devm_ioremap(dev, res->start, resource_size(res));

	v->nclks = devm_clk_bulk_get_all(dev, &v->clks);
	if (v->nclks <= 0)
		return v->nclks ? v->nclks : -EINVAL;

	v->slots[PD10_VCODEC_SLOT_VDEC].irq = platform_get_irq_optional(pdev, 0);
	v->slots[PD10_VCODEC_SLOT_VENC].irq = platform_get_irq_optional(pdev, 1);
	v->m4u_irq = platform_get_irq_optional(pdev, 2);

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
			if (!v->m4u_pt_cpu || !pd10_m4u_pt_aligned((u64)v->m4u_pt_dma)) {
				dev_warn(dev, "M4U PT alloc failed; keeping M4U bypass\n");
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

	v->misc.minor = MISC_DYNAMIC_MINOR;
	v->misc.name = "pd10-vcodec";
	v->misc.fops = &pd10_vcodec_fops;
	ret = misc_register(&v->misc);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, v);
	dev_info(dev, "PD10 Vcodec skeleton ready (m4u_pt=%u m4u_active=%u)\n",
		 !!v->m4u_pt_cpu, v->m4u_active);
	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 11, 0)
static void pd10_vcodec_drv_remove(struct platform_device *pdev)
{
	struct pd10_vcodec_drv *v = platform_get_drvdata(pdev);

	if (v)
		misc_deregister(&v->misc);
}
#else
static int pd10_vcodec_drv_remove(struct platform_device *pdev)
{
	struct pd10_vcodec_drv *v = platform_get_drvdata(pdev);

	if (v)
		misc_deregister(&v->misc);
	return 0;
}
#endif

static const struct of_device_id pd10_vcodec_drv_ids[] = {
	{ .compatible = "yecon,pd10-vcodec-drv" },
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
