// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 / PD10 SGX531 Stage-1 bring-up probe (opt-in only via PD10_SGX_PROBE=1).
 * Powers MM2/SGX clocks, optionally enables MMSYS2_CONFG+0x400 bit 2, checks
 * MMSYS2_CONFG+0x504 (MFG_CORE_CK_SEL) before touching 0xC2060000, and reads
 * ONLY safe pre-reset SGX531 identity/clock/BIF registers (sgx531defs.h).
 * DRM exposes the USSE test and an explicit, experimental host-tiled render.
 */
#include <linux/atomic.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include <linux/wait.h>
#include <linux/mm.h>
#include "pd10-sgx-policy.h"
#if IS_ENABLED(CONFIG_DRM)
#include <linux/workqueue.h>
#include <linux/ktime.h>
#include <linux/sched.h>
#include <linux/capability.h>
#include "pd10-flip.h"
#include <linux/scatterlist.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_mm.h>
#include <drm/drm_prime.h>
#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
#include <drm/drm_atomic_helper.h>
#include <drm/drm_atomic_state_helper.h>
#include <drm/drm_connector.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_mode_config.h>
#include <drm/drm_modeset_helper_vtables.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_simple_kms_helper.h>
#include <drm/drm_vblank.h>
#endif
#include "pd10-sgx-uapi.h"
#include "pd10-sgx-stage6.h"
#include "pd10-sgx-faza2.h"
#endif

#define SGX531_CLKGATECTL    0x0000
#define SGX531_CLKGATECTL2   0x0004
#define SGX531_CLKGATESTATUS 0x0008
#define SGX531_CORE_ID       0x0020
#define SGX531_CORE_REV      0x0024
#define SGX531_SOFT_RESET    0x0080
#define SGX531_EVT_ENABLE2   0x0110 /* libsrv_init.so 0x1884 */
#define SGX531_EVT_CLEAR2    0x0114
#define SGX531_EVENT_STATUS2 0x0118
#define SGX531_EVENT_STATUS  0x012C
#define SGX531_EVT_ENABLE    0x0130
#define SGX531_EVT_CLEAR     0x0134
/* 0x0138 completion-bit meanings below are a reference from SGX530. */
#define SGX53X_CACHE_STATUS  0x0138
#define SGX531_EVT_TIMER     0x013C /* libsrv_init.so 0x1894 */
#define SGX531_EVT_MADD_DONE BIT(26)
#define SGX531_TA_KICK       PD10_SGX_TA_KICK
#define SGX531_ISP_BGOBJ     PD10_SGX_ISP_BGOBJ
#define SGX531_ISP_RENDER    PD10_SGX_ISP_RENDER
#define SGX531_ISP_RGN_BASE  PD10_SGX_ISP_RGN_BASE
#define SGX531_3D_KICK       PD10_SGX_3D_KICK
#define SGX531_ISP_BGOBJ_ADDR PD10_SGX_ISP_BGOBJ_ADDR
#define SGX531_MNE_CTRL      0x04E8 /* libsrv_init.so 0x18d4 */
#define SGX531_EDM_MASK      0x0804 /* libsrv_init.so 0x1908 */
#define SGX531_USE_G0        0x0A00 /* libsrv_init.so 0x1920 */
#define SGX531_USE_INVAL     PD10_SGX_USE_INVAL
#define SGX531_USE_CODE_BASE0 0x0A0C
#define SGX531_USE_CODE_BASE10 0x0A34 /* Vertex USE code base 10 */
#define PD10_SGX_TA_MIN_BYTES  (0x20000U + 4096U * 768U)
#define SGX531_USE_CODE_BASE15 0x0A48 /* Event-DM USE code base (libsrv_init.so 0x1990) */
#define SGX531_DMS_CTRL      0x0A58 /* EVENT_PDS_ENABLE (libsrv_init.so 0x1a14, deinit 0x1a74) */
#define SGX531_PIX_EVT_ADDR  PD10_SGX_PIX_EVT_ADDR
#define SGX531_PIX_EVT_CFG   PD10_SGX_PIX_EVT_CFG
#define SGX531_EDM_ADDR      0x0A68 /* libsrv_init.so 0x19e4 */
#define SGX531_EDM_DSIZE     0x0A6C /* libsrv_init.so 0x19f4 */
#define SGX531_EDM_CTRL      0x0A70 /* libsrv_init.so 0x1a04, deinit 0x1aa8 */
#define SGX531_DMS_G1        0x0A74 /* libsrv_init.so 0x18c0 */
#define SGX531_DMS_G4        0x0A78 /* libsrv_init.so 0x18e4 */
#define SGX531_DMS_G2        0x0A7C /* libsrv_init.so 0x18a4 */
#define SGX531_DMS_G3        0x0A80 /* libsrv_init.so 0x18b4 */
#define SGX531_PDS_EXEC_BASE 0x0AB8 /* PDS execution heap base (libsrv_init.so 0x19b0) */
#define SGX531_PDS_KICK_SZ   0x0ABC /* libsrv_init.so 0x18f4 */
#define SGX531_EVENT_KICK2    0x0AC0 /* EUR_CR_EVENT_KICK2 (stock pvrsrvkm.ko 0x176a8) */
#define SGX531_EVENT_KICKER  0x0AC4 /* Event-DM PDS program VA (libsrv_init.so 0x19d4) */
#define SGX531_EVENT_TIMER   0x0ACC /* libsrv_init.so 0x16d8 */
#define SGX531_PDS_INV0      PD10_SGX_PDS_INV0
#define SGX531_PDS_INV1      PD10_SGX_PDS_INV1
#define SGX531_PDS_CSC_KICK  0x0AE0
#define SGX531_PDS_PC_BASE   0x0B2C /* RO debug EUR_CR_PDS_PC_BASE (stock pvrsrvkm.ko) */
#define SGX531_PDS_INV       0x0B30 /* EUR_CR_PDS_INV_CSC (libsrv_init.so 0x19c0) */
#define SGX531_BIF_CTRL      0x0C00
#define SGX531_BIF_INT_STAT  0x0C04
#define SGX531_BIF_FAULT     0x0C08
#define SGX531_BIF_DIR_BASE0 0x0C84
#define SGX531_BIF_TA_REQ_BASE 0x0C90
#define SGX531_BIF_MEM_REQ   0x0CA8
#define SGX531_BIF_3D_REQ_BASE 0x0CAC
#define SGX531_BIF_ZLS_REQ_BASE 0x0CB0
#define SGX531_MNE_D00     0x0D00

#define PD10_SGX_VA_START    0x00400000ULL
#define PD10_SGX_VA_SIZE     0x0ec00000ULL /* 0x00400000..0x0effffff inside 28-bit BIF */
#define PD10_SGX_BO_MAX_SIZE (8U * 1024U * 1024U)
#define PD10_SGX_NCLKS       7U

#define MMSYS2_MFG_CTL       0x0000 /* 0xc20c0400 */
#define MMSYS2_MFG_CK_SEL    0x0104 /* 0xc20c0504 */
#define MMSYS2_MFG_IDLE      0x0118 /* 0xc20c0518 */
#define APMIXED_MFG_CK_EN    0x0c00U /* 0xc000706c bits [11:10] */

#define LARB3_STAT           0x0000 /* 0xc20c1000 */
#define LARB3_CON            0x0010 /* 0xc20c1010 */
#define LARB3_OSTD_EN        0x0070 /* 0xc20c1070 */
#define LARB3_BWL_EN         0x0074 /* 0xc20c1074 */
#define LARB3_MMU_EN         0x0200 /* 0xc20c1200 */

#define GDC_00               0x0000 /* 0xc20c4000 */
#define GDC_04               0x0004
#define GDC_08               0x0008
#define GDC_0C               0x000c
#define GDC_50               0x0050
#define GDC_5C               0x005c

struct pd10_bif_sample {
	u32 status, fault;
};

struct pd10_sgx_probe {
	u32 mmsys2_400_before, mmsys2_400_after, mmsys2_400_restored;
	u32 mmsys2_504_before, mmsys2_504_after, mmsys2_504_restored, mmsys2_518;
	u16 apmixed_706c_before, apmixed_706c_after;
	u32 larb3_stat, larb3_con, larb3_70, larb3_74, larb3_mmu_en;
	u32 larb3_70_after, larb3_74_after, larb3_70_restored, larb3_74_restored;
	u32 gdc_00, gdc_04, gdc_08, gdc_0c, gdc_50, gdc_5c;
	u32 gdc_08_after, gdc_50_after, gdc_5c_after;
	u32 clkgatectl, clkgatectl2, clkgatestatus;
	u32 core_id, core_rev, soft_reset, bif_ctrl, bif_int_stat;
	u32 post_rst_id, post_rst_rev, post_rst_soft_reset, post_rst_bif_ctrl, post_rst_bif_int, post_rst_idle;
	u32 s3_dir_base_written, s3_dir_base_read, s3_bif_ctrl, s3_bif_int, s3_bif_fault, s3_mem_req, s3_event_stat;
	u32 s3b_evt_stat2, s3b_evt_en_read, s3b_pds_pc_base, s3b_bif_bank0, s3b_use_base0;
	u32 s4c_clkgate1, s4c_clkgate2, s4c_clkstat;
	u32 s4c_use_base15, s4c_pds_exec_base, s4c_event_kicker, s4c_bif_int;
	u32 s4d_pds_pc_before, s4d_pds_pc_after, s4d_bif_int, s4d_bif_fault;
	u32 s4d_evt_stat, s4d_mem_req, s4d_idle;
	u32 s4d_probe_bif_int, s4d_probe_bif_fault, s4f_irq_evt;
	u32 s4f_use_bif_int, s4f_use_bif_fault, s4f_pds_w0, s4f_kick_val;
	u32 s4f_d00_after, s4f_clkstat_after, s5a_out0, s5a_out1;
	void __iomem *sgx_base;
	void __iomem *sgx, *mm2, *ap, *larb3, *gdc;
	struct clk_bulk_data clks[PD10_SGX_NCLKS];
	struct mutex hw_lock;
	struct pd10_sgx_stats stats;
	u32 dt_clk_sel;
	bool dt_mmsys2_en;
	int irq, s3_irq_ret, drm_minor;
	atomic_t irq_spurious, irq_sw_hits, irq_ta_hits, irq_3d_hits;
	wait_queue_head_t irq_wq;
	enum pd10_sgx_mmio_gate gate;
	bool mmsys2_present, mmsys2_enabled, mmsys2_504_enabled, apmixed_present;
	bool larb3_present, larb3_m4u_bypass, gdc_present;
	bool mmio_read, valid_id, stage2b_ran, post_rst_valid, post_rst_idle_ok;
	bool stage3a_ran, s3_pd_ok, s3_inval_ok, s3_fault_zero, s3_irq_reg_ok;
	bool stage3b_ran, s3b_bif_2lvl_ok, s3b_evt_en_ok, s3b_pds_pc_idle, drm_registered;
	bool stage4c_ran, s4c_clkgate_ok, s4c_use15_ok, s4c_pds_base_ok, s4c_kicker_ok, s4c_bif_clean;
	bool stage4d_ran, s4d_bif_clean, s4d_idle_ok, s4d_probe_fault_hit, irq_expect, stage4f_ran, s4f_use_fault_hit;
	bool stage5a_ran, s5a_out_ok;
#if IS_ENABLED(CONFIG_DRM)
	struct device *dev;
	struct drm_device *drm;
#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
	struct drm_simple_display_pipe kms_pipe;
	struct drm_connector kms_conn;
	bool kms_ready;
	void *kms_xr24_cpu[2];
	dma_addr_t kms_xr24_dma[2];
	u8 kms_xr24_slot;
	struct drm_pd10_sgx_kms_status kms_status; /* protected by drm->event_lock */
#endif
	struct mutex mmu_lock;
 struct drm_file *lcd_owner;
 struct drm_gem_object *front, *quarantine;
 bool queue_fault;
 bool ht_recovery_failed; /* protected by hw_lock */
 u32 reset_count;
	spinlock_t bif_lock;
	bool trace_render, bif_irq_seen;
	const char *bif_first_phase;
	struct pd10_bif_sample bif_first, bif_irq;
	struct drm_mm mm;
	bool mm_ready;
	struct {
		bool active;
		u32 pb_base, rgn_va, pds_base, use_base;
		u32 pixev_off, pixev_rows, last_tile, bg_depth;
	} ht_cur;
	u32 *mmu_pd_cpu;
	dma_addr_t mmu_pd_dma;
	u32 *mmu_pt_cpu[64];
	dma_addr_t mmu_pt_dma[64];
	u16 mmu_pt_refs[64];
	u32 mmu_alloc_pages;
	u32 *submit_pt_cpu, *submit_pds_cpu, *submit_use_cpu, *pb_cpu;
	dma_addr_t submit_pt_dma, submit_pds_dma, submit_use_dma, pb_dma;
	size_t pb_size;
#endif
};

static irqreturn_t pd10_sgx_probe_isr(int irq, void *data);

#if IS_ENABLED(CONFIG_DRM)
struct pd10_sgx_bo {
	struct drm_gem_object base;
	struct drm_mm_node node;
	void *cpu_addr;
	dma_addr_t dma_addr;
	struct page **pages;
	u32 npages;
	size_t size;
	bool mapped;
 u64 generation;
};

static int pd10_sgx_mmu_map_bo(struct pd10_sgx_probe *s, struct pd10_sgx_bo *bo)
{
	u32 pages = (u32)(bo->size >> 12);
	u32 i;
	int ret = 0;

	mutex_lock(&s->mmu_lock);
	ret = drm_mm_insert_node_generic(&s->mm, &bo->node, bo->size, 4096U, 0,
					 DRM_MM_INSERT_BEST);
	if (ret) {
		mutex_unlock(&s->mmu_lock);
		return ret;
	}

	for (i = 0; i < pages; i++) {
		u32 va = (u32)bo->node.start + (i << 12);
		u32 pd_i = pd10_sgx_bif_pd_index(va);
		u32 pt_i = pd10_sgx_bif_pt_index(va);
		dma_addr_t pa = bo->pages ? (dma_addr_t)page_to_phys(bo->pages[i]) :
				(bo->dma_addr + ((dma_addr_t)i << 12));
		u32 pte = pd10_sgx_bif_entry((unsigned long long)pa);

		if (!pte) {
			ret = -EFAULT;
			break;
		}
		if (!s->mmu_pt_cpu[pd_i]) {
			dma_addr_t pt_dma = 0;
			u32 *pt_cpu = dma_alloc_coherent(s->dev, 4096U, &pt_dma, GFP_KERNEL);
			u32 pde;

			if (!pt_cpu || !pd10_sgx_bif_dir_aligned((unsigned long long)pt_dma)) {
				if (pt_cpu)
					dma_free_coherent(s->dev, 4096U, pt_cpu, pt_dma);
				ret = -ENOMEM;
				break;
			}
			memset(pt_cpu, 0, 4096U);
			pde = pd10_sgx_bif_entry((unsigned long long)pt_dma);
			s->mmu_pt_cpu[pd_i] = pt_cpu;
			s->mmu_pt_dma[pd_i] = pt_dma;
			s->mmu_pd_cpu[pd_i] = pde;
		}
		s->mmu_pt_cpu[pd_i][pt_i] = pte;
		s->mmu_pt_refs[pd_i]++;
	}

	if (ret) {
		while (i > 0) {
			u32 va, pd_i, pt_i;

			i--;
			va = (u32)bo->node.start + (i << 12);
			pd_i = pd10_sgx_bif_pd_index(va);
			pt_i = pd10_sgx_bif_pt_index(va);
			if (s->mmu_pt_cpu[pd_i]) {
				s->mmu_pt_cpu[pd_i][pt_i] = 0U;
				if (s->mmu_pt_refs[pd_i] > 0)
					s->mmu_pt_refs[pd_i]--;
				if (s->mmu_pt_refs[pd_i] == 0) {
					s->mmu_pd_cpu[pd_i] = 0U;
					dma_free_coherent(s->dev, 4096U,
							  s->mmu_pt_cpu[pd_i],
							  s->mmu_pt_dma[pd_i]);
					s->mmu_pt_cpu[pd_i] = NULL;
					s->mmu_pt_dma[pd_i] = 0;
				}
			}
		}
		drm_mm_remove_node(&bo->node);
		mutex_unlock(&s->mmu_lock);
		return ret;
	}

	wmb();
	bo->mapped = true;
	s->mmu_alloc_pages += pages;
	mutex_unlock(&s->mmu_lock);
	return 0;
}

static void pd10_sgx_mmu_unmap_bo(struct pd10_sgx_probe *s, struct pd10_sgx_bo *bo)
{
	u32 pages = (u32)(bo->size >> 12);
	u32 i;

	if (!bo->mapped)
		return;
	mutex_lock(&s->mmu_lock);
	for (i = 0; i < pages; i++) {
		u32 va = (u32)bo->node.start + (i << 12);
		u32 pd_i = pd10_sgx_bif_pd_index(va);
		u32 pt_i = pd10_sgx_bif_pt_index(va);

		if (s->mmu_pt_cpu[pd_i]) {
			s->mmu_pt_cpu[pd_i][pt_i] = 0U;
			if (s->mmu_pt_refs[pd_i] > 0)
				s->mmu_pt_refs[pd_i]--;
			if (s->mmu_pt_refs[pd_i] == 0) {
				s->mmu_pd_cpu[pd_i] = 0U;
				dma_free_coherent(s->dev, 4096U,
						  s->mmu_pt_cpu[pd_i],
						  s->mmu_pt_dma[pd_i]);
				s->mmu_pt_cpu[pd_i] = NULL;
				s->mmu_pt_dma[pd_i] = 0;
			}
		}
	}
	wmb();
	drm_mm_remove_node(&bo->node);
	if (s->mmu_alloc_pages >= pages)
		s->mmu_alloc_pages -= pages;
	else
		s->mmu_alloc_pages = 0U;
	bo->mapped = false;
	mutex_unlock(&s->mmu_lock);
}

static void pd10_sgx_bo_free(struct drm_gem_object *obj)
{
	struct pd10_sgx_bo *bo = container_of(obj, struct pd10_sgx_bo, base);
	struct pd10_sgx_probe *s = obj->dev->dev_private;

	pd10_sgx_mmu_unmap_bo(s, bo);
	if (bo->pages) {
		u32 i;

		if (bo->cpu_addr)
			vunmap(bo->cpu_addr);
		for (i = 0; i < bo->npages; i++) {
			if (bo->pages[i])
				__free_page(bo->pages[i]);
		}
		kvfree(bo->pages);
	} else if (bo->cpu_addr) {
		dma_free_coherent(s->dev, bo->size, bo->cpu_addr, bo->dma_addr);
	}
	drm_gem_object_release(obj);
	kfree(bo);
}

static int pd10_sgx_bo_mmap(struct drm_gem_object *obj, struct vm_area_struct *vma)
{
	struct pd10_sgx_bo *bo = container_of(obj, struct pd10_sgx_bo, base);
	struct pd10_sgx_probe *s = obj->dev->dev_private;
	unsigned long size = vma->vm_end - vma->vm_start;

	if (!bo->cpu_addr || size > bo->size)
		return -EINVAL;
	vma->vm_pgoff = 0;
	if (bo->pages) {
		u32 i, n = (u32)(size >> 12);

		vma->vm_flags |= VM_IO | VM_PFNMAP | VM_DONTEXPAND | VM_DONTDUMP;
		vma->vm_page_prot = pgprot_writecombine(vma->vm_page_prot);
		for (i = 0; i < n; i++) {
			int r = remap_pfn_range(vma, vma->vm_start + ((unsigned long)i << 12),
						page_to_pfn(bo->pages[i]), PAGE_SIZE,
						vma->vm_page_prot);
			if (r)
				return r;
		}
		return 0;
	}
	vma->vm_flags &= ~VM_PFNMAP;
	return dma_mmap_coherent(s->dev, vma, bo->cpu_addr, bo->dma_addr, bo->size);
}

static struct sg_table *pd10_sgx_bo_get_sg_table(struct drm_gem_object *obj)
{
	struct pd10_sgx_bo *bo = container_of(obj, struct pd10_sgx_bo, base);
	struct pd10_sgx_probe *s = obj->dev->dev_private;
	struct sg_table *sgt;
	int ret;

	if (bo->pages)
		return drm_prime_pages_to_sg(obj->dev, bo->pages, bo->npages);
	if (!bo->cpu_addr)
		return ERR_PTR(-EINVAL);
	sgt = kzalloc(sizeof(*sgt), GFP_KERNEL);
	if (!sgt)
		return ERR_PTR(-ENOMEM);
	ret = dma_get_sgtable(s->dev, sgt, bo->cpu_addr, bo->dma_addr, bo->size);
	if (ret < 0) {
		kfree(sgt);
		return ERR_PTR(ret);
	}
	return sgt;
}

/* GEM and PRIME each take a reference for the mapped VMA. */
static const struct vm_operations_struct pd10_sgx_gem_vm_ops = {
	.open = drm_gem_vm_open,
	.close = drm_gem_vm_close,
};

static const struct drm_gem_object_funcs pd10_sgx_gem_funcs = {
	.free = pd10_sgx_bo_free,
	.mmap = pd10_sgx_bo_mmap,
	.vm_ops = &pd10_sgx_gem_vm_ops,
	.get_sg_table = pd10_sgx_bo_get_sg_table,
};

static int pd10_sgx_ioctl_get_param(struct drm_device *drm, void *data,
				    struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct drm_pd10_sgx_param *p = data;

	memset(p, 0, sizeof(*p));
	p->core_id = s->core_id;
	p->core_rev = s->core_rev;
	p->bif_va_bits = 28U;
	p->irq = (s->irq > 0) ? (u32)s->irq : 0U;
	p->stage3b_ok = (s->stage3b_ran && s->s3b_bif_2lvl_ok && s->s3b_evt_en_ok) ? 1U : 0U;
	p->bif_pd_dma = (u32)s->mmu_pd_dma;
	p->bif_bank0 = s->s3b_bif_bank0;
	p->use_code_base0 = s->s3b_use_base0;
	mutex_lock(&s->mmu_lock);
	p->mm_alloc_pages = s->mmu_alloc_pages;
	mutex_unlock(&s->mmu_lock);
	return 0;
}

static int pd10_sgx_ioctl_bo_create(struct drm_device *drm, void *data,
				    struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct drm_pd10_sgx_bo_create *args = data;
	struct pd10_sgx_bo *bo;
	size_t size;
	int ret;

	if (args->flags != 0U || args->size == 0U || args->size > PD10_SGX_BO_MAX_SIZE)
		return -EINVAL;
	size = ALIGN(args->size, 4096U);
	if (size == 0U || size > PD10_SGX_BO_MAX_SIZE)
		return -EINVAL;

	bo = kzalloc(sizeof(*bo), GFP_KERNEL);
	if (!bo)
		return -ENOMEM;

	bo->size = size;
	bo->base.funcs = &pd10_sgx_gem_funcs;
	drm_gem_private_object_init(drm, &bo->base, size);

	if (size > (4U * 1024U * 1024U)) {
		u32 i, np = (u32)(size >> 12);

		bo->pages = kvmalloc_array(np, sizeof(*bo->pages), GFP_KERNEL | __GFP_ZERO);
		if (!bo->pages) {
			drm_gem_object_put(&bo->base);
			return -ENOMEM;
		}
		bo->npages = np;
		for (i = 0; i < np; i++) {
			bo->pages[i] = alloc_page(GFP_KERNEL | __GFP_ZERO);
			if (!bo->pages[i] ||
			    (unsigned long long)page_to_phys(bo->pages[i]) > 0xfffff000ULL) {
				drm_gem_object_put(&bo->base);
				return -ENOMEM;
			}
		}
		bo->cpu_addr = vmap(bo->pages, np, VM_MAP, PAGE_KERNEL);
		if (!bo->cpu_addr) {
			drm_gem_object_put(&bo->base);
			return -ENOMEM;
		}
		bo->dma_addr = (dma_addr_t)page_to_phys(bo->pages[0]);
	} else {
		bo->cpu_addr = dma_alloc_coherent(s->dev, size, &bo->dma_addr, GFP_KERNEL);
		if (!bo->cpu_addr || !pd10_sgx_bif_dir_aligned((unsigned long long)bo->dma_addr) ||
		    ((unsigned long long)bo->dma_addr + size - 1ULL) > 0xffffffffULL) {
			drm_gem_object_put(&bo->base);
			return -ENOMEM;
		}
		memset(bo->cpu_addr, 0, size);
	}

	ret = pd10_sgx_mmu_map_bo(s, bo);
	if (ret) {
		drm_gem_object_put(&bo->base);
		return ret;
	}

	ret = drm_gem_handle_create(file, &bo->base, &args->handle);
	if (ret) {
		drm_gem_object_put(&bo->base);
		return ret;
	}

	args->gpu_va = (u32)bo->node.start;
	args->dma_addr = (u32)bo->dma_addr;
	args->actual_size = (u32)size;
	drm_gem_object_put(&bo->base);
	return 0;
}

static void pd10_sgx_prepare_fill(struct pd10_sgx_probe *s, u32 target_va,
				  const struct drm_pd10_sgx_submit *args)
{
	u32 *pds = s->submit_pds_cpu;
	u32 *use = s->submit_use_cpu;
	u32 idx = 0, i;

	/* Prepare PDS DOUTU+HALT + USSE memory-fill shader before touching HW. */
	memset(pds, 0, 4096U);
	memset(use, 0, 4096U);
	pds[0] = PD10_SGX_PDS_DOUTU0_EVT;
	pds[1] = PD10_SGX_PDS_DOUTU1_EVT;
	pds[2] = PD10_SGX_PDS_DOUTU2_EVT;
	pds[3] = 0U;
	pds[4] = PD10_SGX_PDS_INST_DOUTU;
	pds[5] = PD10_SGX_PDS_INST_HALT;

	use[idx++] = pd10_sgx_use_limm_lo(1U, target_va);
	use[idx++] = pd10_sgx_use_limm_hi(target_va);
	use[idx++] = pd10_sgx_use_limm_lo(2U, args->color0);
	use[idx++] = pd10_sgx_use_limm_hi(args->color0);
	use[idx++] = pd10_sgx_use_limm_lo(3U, args->color1);
	use[idx++] = pd10_sgx_use_limm_hi(args->color1);
	for (i = 0; i < args->dword_count; i++) {
		u32 reg = 2U;

		if (args->pattern == PD10_SGX_PAT_CHECKER)
			reg = (i & 1U) ? 3U : 2U;
		else if (args->pattern == PD10_SGX_PAT_STRIPES)
			reg = ((i >> 2) & 1U) ? 3U : 2U;
		else if (args->pattern == PD10_SGX_PAT_TRIANGLE) {
			u32 row = (args->out_offset / (args->dword_count * 4U)) & 127U;
			u32 mid = args->dword_count / 2U;
			u32 half = row / 2U;

			reg = (i + half >= mid && i <= mid + half) ? 2U : 3U;
		}
		use[idx++] = pd10_sgx_use_st_lo(1U, i, reg);
		use[idx++] = PD10_SGX_USE_ST_HI;
	}
	use[idx++] = PD10_SGX_USE_IDF_LO;
	use[idx++] = PD10_SGX_USE_IDF_HI;
	use[idx++] = PD10_SGX_USE_WDF_LO;
	use[idx++] = PD10_SGX_USE_WDF_HI;
	use[idx++] = PD10_SGX_USE_LIMM_SW_LO;
	use[idx++] = PD10_SGX_USE_LIMM_SW_HI;
	use[idx++] = PD10_SGX_USE_STR_EVT_LO;
	use[idx++] = PD10_SGX_USE_STR_EVT_HI;
	for (i = 0; i < 4U; i++) {
		use[idx++] = PD10_SGX_USE_NOP_END_LO;
		use[idx++] = PD10_SGX_USE_NOP_END_HI;
	}
}

static void pd10_sgx_prepare_3d_registers(void __iomem *sgx, bool clear,
					 bool single_tile, const struct pd10_frame_layout *layout)
{
	/* ISP job without a microkernel or a TA submission. */
	writel(0, sgx + SGX531_EDM_CTRL);
	writel(0, sgx + SGX531_EDM_DSIZE);
	/* Direct ISP jobs have a pixel program but no EDM microkernel. */
	writel(pd10_sgx_use_code_base(PD10_SGX_SUBMIT_USE_VA, 0x01000000U),
	       sgx + SGX531_USE_CODE_BASE0);
	writel(PD10_SGX_DMS_G1 | 0x06c00000U, sgx + SGX531_DMS_G1);
	writel(PD10_SGX_PB_VA, sgx + SGX531_BIF_3D_REQ_BASE);
	writel(clear ? 0 : PD10_SGX_PB_VA + (layout ? layout->headers : PD10_SGX_PB_HEADERS), sgx + SGX531_ISP_RGN_BASE);
	writel(0x02000000U | (PD10_SGX_PB_BG >> 4), sgx + SGX531_ISP_BGOBJ_ADDR);
	writel(clear ? 0x200U : 0x300U, sgx + SGX531_ISP_BGOBJ);
	writel(0x3f800000U, sgx + 0x04b8); /* ISP background depth */
	writel(0x88U, sgx + 0x04c8);       /* ISP misc */
	writel(clear ? 3 : 0, sgx + SGX531_ISP_RENDER);
	writel(0x80U, sgx + PD10_SGX_ISP_CTL);
	writel(0, sgx + 0x040c);           /* first tile */
	writel(layout ? layout->last : (single_tile ? 0 : 0x00030003U), sgx + 0x0410); /* last tile */
	writel(0x100U, sgx + 0x0414);      /* process empty tiles */
	writel(0, sgx + 0x042c);           /* 3D AA disabled */
	writel(0, sgx + 0x0480);           /* ZLS disabled */
	writel(0, sgx + 0x063c);           /* no DPM deallocation for the host PB */
	writel(1, sgx + 0x043c);           /* ISP rasterization mode */
	writel(PD10_SGX_PDS_EVENT, sgx + SGX531_PIX_EVT_ADDR);
	writel(4, sgx + 0x0a60);           /* pixel event PDS data, in rows */
	writel(PD10_SGX_PIX_EVT_CFG_531, sgx + SGX531_PIX_EVT_CFG);
}

/*
 * Follow the transfer invalidate sequence from powervr_sgx with the clocks
 * held on. SGX530's status mask is diagnostic only: a missing bit is not
 * enough to abort a launch on SGX531.
 */
/* PD10_TA_SUBMIT_BIF_MAP_CHECK */
static u32 pd10_sgx_ta_pte_val(struct pd10_sgx_probe *s, u32 va)
{
	u32 pd_idx = pd10_sgx_bif_pd_index(va);
	u32 pt_idx = pd10_sgx_bif_pt_index(va);
	u32 *table;

	if (!s || !s->mmu_pd_cpu || ((va >> 28) != 0U))
		return 0xffffffffU;
	if (!(s->mmu_pd_cpu[pd_idx] & PD10_SGX_BIF_PTE_VALID))
		return 0xfffffffeU;
	table = pd_idx ? s->mmu_pt_cpu[pd_idx] : s->submit_pt_cpu;
	return table ? table[pt_idx] : 0xfffffffdU;
}

static void pd10_sgx_ta_log_bif_map(struct pd10_sgx_probe *s, u32 va)
{
	if (!s)
		return;
	dev_info(s->dev,
		 "TA_BIF_MAP va=%08x pte_va=%08x pte_vdm=%08x pte00400=%08x pte00413=%08x pte00417=%08x pte00419=%08x bif_ctrl=%08x\n",
		 va,
		 pd10_sgx_ta_pte_val(s, va),
		 pd10_sgx_ta_pte_val(s, va + 0x10100U),
		 pd10_sgx_ta_pte_val(s, 0x00400000U),
		 pd10_sgx_ta_pte_val(s, 0x00413000U),
		 pd10_sgx_ta_pte_val(s, 0x00417000U),
		 pd10_sgx_ta_pte_val(s, 0x00419000U),
		 s->sgx ? readl(s->sgx + SGX531_BIF_CTRL) : 0U);
}

static void pd10_sgx_stage6_invalidate(struct pd10_sgx_probe *s, bool quiet)
{
	void __iomem *sgx = s->sgx;
	const u32 sgx530_done = 0x45;
	u32 before, status, event;
	unsigned int i;

	writel(SGX531_EVT_MADD_DONE, sgx + SGX531_EVT_CLEAR);
	before = readl(sgx + SGX53X_CACHE_STATUS);
	writel(1, sgx + SGX531_PDS_INV1);
	writel(1, sgx + SGX531_PDS_CSC_KICK);
	writel(readl(sgx + SGX531_EDM_MASK) | BIT(28), sgx + SGX531_EDM_MASK);
	writel(1, sgx + SGX531_USE_INVAL);
	for (i = 0; i < 200; i++) {
		status = readl(sgx + SGX53X_CACHE_STATUS);
		event = readl(sgx + SGX531_EVENT_STATUS);
		if (((status & ~before) & sgx530_done) == sgx530_done &&
		    (event & SGX531_EVT_MADD_DONE))
			break;
		udelay(10);
	}
	if (quiet)
		return;
	dev_info(s->dev,
		"Stage 6 cache pre-kick BEFORE=%08x STATUS=%08x NEW=%08x CACHE_MASK=%08x MADD_DONE=%u WAIT_POLLS=%u\n",
		before, status, status & ~before, sgx530_done,
		!!(event & SGX531_EVT_MADD_DONE), i);
}

/* Serialize the first status/address pair with the IRQ acknowledgement.
 * No table walking, sleeping or logging in the hard IRQ. */
static bool pd10_sgx_bif_capture(struct pd10_sgx_probe *s, const char *phase,
				 struct pd10_bif_sample *out)
{
	unsigned long flags;
	struct pd10_bif_sample v;
	bool bad;

	spin_lock_irqsave(&s->bif_lock, flags);
	v.status = readl(s->sgx + SGX531_BIF_INT_STAT);
	v.fault = readl(s->sgx + SGX531_BIF_FAULT);
	bad = pd10_sgx_bif_error(v.status, v.fault);
	if (bad && !s->bif_first_phase) {
		s->bif_first_phase = phase;
		s->bif_first = v;
	}
	if (out)
		*out = v;
	spin_unlock_irqrestore(&s->bif_lock, flags);
	return bad;
}

/* Called after free_irq(), before reset and while the GEM and PB are pinned. */
static void pd10_sgx_report_fault(struct pd10_sgx_probe *s, u32 scene, u32 target)
{
	struct pd10_bif_sample first = s->bif_first;
	u32 va = first.fault & PD10_SGX_BIF_VA_MASK;
	u32 pd = pd10_sgx_bif_pd_index(va), pt = pd10_sgx_bif_pt_index(va);
	u32 pde, expected, pte = 0, *table;
	const char *area, *state;
	bool dir_ok = (readl(s->sgx + SGX531_BIF_DIR_BASE0) & 0xfffff000U) ==
		      (u32)s->mmu_pd_dma;

	mutex_lock(&s->mmu_lock);
	table = pd ? s->mmu_pt_cpu[pd] : s->submit_pt_cpu;
	expected = table ? pd10_sgx_bif_entry(pd ? s->mmu_pt_dma[pd] : s->submit_pt_dma) : 0;
	pde = READ_ONCE(s->mmu_pd_cpu[pd]);
	if (dir_ok && table && expected && pde == expected)
		pte = READ_ONCE(table[pt]);
	state = pd10_sgx_mapping_state(dir_ok, pde, expected, pte);
	mutex_unlock(&s->mmu_lock);
	area = pd10_sgx_page_area(va, target);
	dev_warn(s->dev, "Stage 6 MMU SCENE=%u FIRST=%s STATUS=%08x FAULT=%08x REQ=%04x PF_N_RW=%u SB=%02x VA=%08x PD=%u PT=%u AREA=%s DIR_OK=%u PDE_VALID=%u PTE_CHECKED=%u PTE_VALID=%u MAP=%s\n",
		 scene, s->bif_first_phase, first.status, first.fault,
		 first.status & PD10_SGX_BIF_FAULT_MASK, !!(first.status & PD10_SGX_BIF_PF_N_RW),
		 (first.fault & PD10_SGX_BIF_SB_MASK) >> 4, va, pd, pt, area, dir_ok,
		 !!(pde & 1U), !!(dir_ok && expected && pde == expected), !!(pte & 1U), state);
}

static bool pd10_sgx_drain_reads(void __iomem *sgx)
{
	unsigned int poll;

	for (poll = 0; poll < 100; poll++) {
		if (!(readl(sgx + SGX531_BIF_MEM_REQ) & PD10_SGX_BIF_MEM_REQ_MASK))
			return true;
		udelay(10);
	}
	return false;
}

static int pd10_sgx_wait_3d(struct pd10_sgx_probe *s,
			   struct drm_pd10_sgx_render3d *render, bool large)
{
	void __iomem *sgx = s->sgx;
	ktime_t start = ktime_get();
	unsigned long timeout = msecs_to_jiffies(large ? 1200U : 40U);

	if (timeout == 0)
		timeout = 1;
	wait_event_timeout(s->irq_wq,
			   atomic_read(&s->irq_3d_hits) != 0 ||
			   !pd10_sgx_bif_fault_clean(readl(sgx + SGX531_BIF_INT_STAT)),
			   timeout);
	render->irq_hits = (u32)atomic_read(&s->irq_3d_hits);
	render->event_status = READ_ONCE(s->s4f_irq_evt) | readl(sgx + SGX531_EVENT_STATUS);
	render->bif_int_stat = readl(sgx + SGX531_BIF_INT_STAT);
	render->bif_fault = readl(sgx + SGX531_BIF_FAULT);

	if (large && !render->irq_hits)
		dev_warn_ratelimited(s->dev, "Stage 6 wait_3d timeout: %lldms large=1\n",
				     (long long)ktime_to_ms(ktime_sub(ktime_get(), start)));
	if (render->bif_fault || !pd10_sgx_bif_fault_clean(render->bif_int_stat))
		return -EIO;
	return render->irq_hits ? 0 : -ETIMEDOUT;
}

/* SGX531 rev 110 BRN34028: USEC bypass is bit 8 of MNE_CTRL.
 * Preserve the stock 0x8180 write. Only observe the setting here. */
static void pd10_stage6_trace(struct pd10_sgx_probe *s, u32 scene, const char *phase)
{
	void __iomem *base = s->sgx;
	u32 mne = readl(base + SGX531_MNE_D00);

	dev_info(s->dev, "Stage 6 SCENE=%u PHASE=%s EVENT=%08x EVENT2=%08x MNE_D00=%08x USEC_BYP=%u BIF=%08x CACHE=%08x\n",
		 scene, phase, readl(base + SGX531_EVENT_STATUS),
		 readl(base + SGX531_EVENT_STATUS2), mne, !!(mne & BIT(8)),
		 readl(base + SGX531_BIF_INT_STAT), readl(base + SGX53X_CACHE_STATUS));
}

static u32 pd10_sgx_wait_mfg_idle(struct pd10_sgx_probe *s, u32 mm2_400_cur,
				  u32 mm2_504_cur, u32 l3_mmu)
{
	void __iomem *mm2 = s->mm2;
	void __iomem *sgx = s->sgx;
	u32 idle = readl(mm2 + MMSYS2_MFG_IDLE);
	int poll;

	for (poll = 0; !(idle & 0x1U) && poll < 500; poll++) {
		udelay(10);
		idle = readl(mm2 + MMSYS2_MFG_IDLE);
	}
	if (!(idle & 0x1U) && sgx && s->valid_id &&
	    pd10_sgx_mmio_gate(1, mm2_400_cur, mm2_504_cur) == PD10_SGX_MMIO_OK &&
	    pd10_sgx_larb3_m4u_bypass(l3_mmu)) {
		dev_warn_ratelimited(s->dev,
			"MFG_PRE_RESET: idle=%08x memreq=%08x bif=%08x/%08x evt=%08x/%08x clkstat=%08x\n",
			idle, readl(sgx + SGX531_BIF_MEM_REQ),
			readl(sgx + SGX531_BIF_INT_STAT), readl(sgx + SGX531_BIF_FAULT),
			readl(sgx + SGX531_EVENT_STATUS), readl(sgx + SGX531_EVENT_STATUS2),
			readl(sgx + SGX531_CLKGATESTATUS));
		writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
		(void)readl(sgx + SGX531_SOFT_RESET);
		udelay(30);
		writel(0U, sgx + SGX531_BIF_DIR_BASE0);
		writel(0U, sgx + SGX531_SOFT_RESET);
		udelay(20);
		writel(0U, sgx + SGX531_CLKGATECTL);
		writel(0U, sgx + SGX531_CLKGATECTL2);
		for (poll = 0; !(idle & 0x1U) && poll < 200; poll++) {
			udelay(10);
			idle = readl(mm2 + MMSYS2_MFG_IDLE);
		}
		if (!(idle & 0x1U))
			dev_warn_ratelimited(s->dev,
				"MFG_IDLE stuck 0 after reset: mm2_400=%08x mm2_504=%08x mm2_518=%08x l3_mmu=%08x clkstat=%08x\n",
				mm2_400_cur, mm2_504_cur, idle, l3_mmu,
				readl(sgx + SGX531_CLKGATESTATUS));
	}
	return idle;
}

static int pd10_sgx_run_hw(struct pd10_sgx_probe *s, u32 target_va,
			   struct drm_pd10_sgx_submit *args,
			   struct drm_pd10_sgx_render3d *render, const struct pd10_frame_layout *layout,
			   struct drm_file *file)
{
	void __iomem *sgx = s->sgx;
	void __iomem *mm2 = s->mm2;
	void __iomem *larb3 = s->larb3;
	void __iomem *gdc = s->gdc;
	u32 mm2_400_old = 0, mm2_504_old = 0, mm2_400_cur, mm2_504_cur, mm2_518;
	u32 l3_70_old, l3_74_old, l3_mmu, gdc_50_old, gdc_5c_old;
	bool mm2_400_en = false, mm2_504_en = false, irq_ok = false;
	u32 use15_want = pd10_sgx_use_code_base(PD10_SGX_SUBMIT_USE_VA,
						PD10_SGX_USE_DM_EVENT);
	u32 i;
	int poll, ret, irq_ret;
	struct pd10_bif_sample pre = {0}, final, waited = {0};
	u32 host_mask = 0;
	bool sample = render && render->scene >= PD10_SGX_RENDER3D_IN0 &&
		      render->scene <= PD10_SGX_RENDER3D_TASK;
	bool quiet = (layout != NULL);

	if (!sgx || !mm2 || !larb3 || !gdc || !s->submit_pds_cpu || !s->submit_use_cpu ||
	    !s->mmu_pd_cpu || !s->stage4f_ran)
		return -ENODEV;
	/* The 3D caller has already populated the PDS, USSE and parameter pages. */
	if (args)
		pd10_sgx_prepare_fill(s, target_va, args);
	dma_wmb();

	ret = clk_bulk_prepare_enable(PD10_SGX_NCLKS, s->clks);
	if (ret)
		return ret;

	if (s->ap) {
		u16 v = readw(s->ap);

		if ((v & APMIXED_MFG_CK_EN) != APMIXED_MFG_CK_EN)
			writew(v | APMIXED_MFG_CK_EN, s->ap);
	}
	mm2_400_old = readl(mm2 + MMSYS2_MFG_CTL);
	if (s->dt_mmsys2_en && !(mm2_400_old & BIT(2))) {
		writel(mm2_400_old | BIT(2), mm2 + MMSYS2_MFG_CTL);
		mm2_400_en = true;
	}
	mm2_400_cur = readl(mm2 + MMSYS2_MFG_CTL);
	mm2_504_old = readl(mm2 + MMSYS2_MFG_CK_SEL);
	if ((mm2_504_old & 0x7U) == 0U && pd10_sgx_clk_sel_valid(s->dt_clk_sel)) {
		writel((mm2_504_old & ~0x7U) | s->dt_clk_sel, mm2 + MMSYS2_MFG_CK_SEL);
		mm2_504_en = true;
		udelay(20);
	}
	mm2_504_cur = readl(mm2 + MMSYS2_MFG_CK_SEL);
	l3_mmu = readl(larb3 + LARB3_MMU_EN);
	mm2_518 = pd10_sgx_wait_mfg_idle(s, mm2_400_cur, mm2_504_cur, l3_mmu);
	if (!pd10_sgx_stage2b_ready(pd10_sgx_mmio_gate(1, mm2_400_cur, mm2_504_cur),
				    s->valid_id, 1, 1, l3_mmu, mm2_518)) {
		dev_warn_ratelimited(s->dev,
			"sgx gate -EAGAIN: mm2_400=%08x mm2_504=%08x mm2_518=%08x l3_mmu=%08x\n",
			mm2_400_cur, mm2_504_cur, mm2_518, l3_mmu);
		ret = -EAGAIN;
		goto out_mm2;
	}

	l3_70_old = readl(larb3 + LARB3_OSTD_EN);
	l3_74_old = readl(larb3 + LARB3_BWL_EN);
	gdc_50_old = readl(gdc + GDC_50);
	gdc_5c_old = readl(gdc + GDC_5C);
	writel(PD10_SGX_LARB3_OSTD_EN, larb3 + LARB3_OSTD_EN);
	writel(PD10_SGX_LARB3_BWL_EN, larb3 + LARB3_BWL_EN);
	writel(0xffffffffU, gdc + GDC_08);
	writel(PD10_SGX_GDC_MODE_E2, gdc + GDC_50);
	writel(0U, gdc + GDC_0C);
	writel(1U, gdc + GDC_0C);
	writel(1U, gdc + GDC_04);
	writel(0U, gdc + GDC_04);
	writel(0x00000400U, gdc + GDC_5C);

	if (render && !sample && !quiet)
		pd10_stage6_trace(s, render->scene, "before-reset");
	writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
	udelay(50);
	writel(0U, sgx + SGX531_BIF_CTRL);
	writel(0U, sgx + SGX531_BIF_DIR_BASE0);
	writel(PD10_SGX_MNE_SYSCACHE_BYP, sgx + SGX531_MNE_D00);
	writel((u32)s->mmu_pd_dma, sgx + SGX531_BIF_DIR_BASE0);
	udelay(20);
	writel(PD10_SGX_SOFT_RESET_BIF_UP, sgx + SGX531_SOFT_RESET);
	udelay(20);
	writel(PD10_SGX_BIF_CTRL_INVALDC, sgx + SGX531_BIF_CTRL);
	writel(0U, sgx + SGX531_BIF_CTRL);
	udelay(20);
	if (!pd10_sgx_drain_reads(sgx)) {
		if (render) {
			render->bif_int_stat = readl(sgx + SGX531_BIF_INT_STAT);
			render->bif_fault = readl(sgx + SGX531_BIF_FAULT);
			dev_err(s->dev, "Stage 6 SCENE=%u BIF_INVAL=TIMEOUT MEMREQ=%08x KICK=0\n",
				render->scene, readl(sgx + SGX531_BIF_MEM_REQ));
		} else {
			dev_err(s->dev, "BIF busy after invalidation, submit cancelled\n");
		}
		ret = -EBUSY;
		goto reset_gpu;
	}
	writel(0U, sgx + SGX531_SOFT_RESET);
	udelay(20);

	writel(readl(sgx + SGX531_EVENT_STATUS), sgx + SGX531_EVT_CLEAR);
	writel(readl(sgx + SGX531_EVENT_STATUS2), sgx + SGX531_EVT_CLEAR2);

	atomic_set(&s->irq_sw_hits, 0);
	if (render) {
		atomic_set(&s->irq_3d_hits, 0);
		s->bif_first_phase = NULL;
		s->bif_irq_seen = false;
		s->bif_irq = (struct pd10_bif_sample){0};
		WRITE_ONCE(s->trace_render, true);
		writel(pd10_sgx_edm_events(1), sgx + SGX531_DMS_CTRL);
		WRITE_ONCE(s->s4f_irq_evt, 0);
	}
	s->sgx_base = sgx;
	irq_ret = s->irq > 0 ?
		request_irq(s->irq, pd10_sgx_probe_isr, 0, "pd10-sgx-submit", s) : -ENXIO;
	irq_ok = irq_ret == 0;

	writel(PD10_SGX_CLKGATECTL_RUN, sgx + SGX531_CLKGATECTL);
	writel(PD10_SGX_CLKGATECTL2_RUN, sgx + SGX531_CLKGATECTL2);
	udelay(20);
	writel(PD10_SGX_MNE_SYSCACHE_BYP, sgx + SGX531_MNE_D00);
	writel(0U, sgx + SGX531_EVENT_TIMER);
	writel(0U, sgx + SGX531_EVT_ENABLE2);
	writel(0U, sgx + SGX531_EVT_TIMER);
	if (s->ht_cur.active) {
		static bool ht_reset_logged;
		if (!ht_reset_logged) {
			ht_reset_logged = true;
			dev_info(s->dev,
				"HT_RESET_REGS dms_g1=%08x dms_g2=%08x dms_g3=%08x dms_g4=%08x use_g0=%08x pds_ksz=%08x\n",
				readl(sgx + SGX531_DMS_G1), readl(sgx + SGX531_DMS_G2),
				readl(sgx + SGX531_DMS_G3), readl(sgx + SGX531_DMS_G4),
				readl(sgx + SGX531_USE_G0), readl(sgx + SGX531_PDS_KICK_SZ));
		}
		writel(PD10_SGX_MNE_CTRL, sgx + SGX531_MNE_CTRL);
		writel(0x0000ffffU, sgx + SGX531_EDM_MASK);
	} else {
		writel(0U, sgx + SGX531_DMS_G2);
		writel(0U, sgx + SGX531_DMS_G3);
		writel(PD10_SGX_DMS_G1, sgx + SGX531_DMS_G1);
		writel(PD10_SGX_MNE_CTRL, sgx + SGX531_MNE_CTRL);
		writel(0U, sgx + SGX531_DMS_G4);
		writel(0x00000040U, sgx + SGX531_PDS_KICK_SZ);
		writel(0x0000ffffU, sgx + SGX531_EDM_MASK);
		writel(0x0007c000U, sgx + SGX531_USE_G0);
	}
	for (i = 0; i < 15U; i++)
		writel(0U, sgx + SGX531_USE_CODE_BASE0 + (i * 4U));
	writel(use15_want, sgx + SGX531_USE_CODE_BASE15);
	writel(PD10_SGX_SUBMIT_PDS_VA, sgx + SGX531_PDS_EXEC_BASE);
	writel(PD10_SGX_PDS_INV_CSC, sgx + SGX531_PDS_INV);
	/* Keep host PBE IRQ independent of event-to-PDS dispatch at 0xa58. */
	writel(render ? 0U : PD10_SGX_SUBMIT_KICKER_VA, sgx + SGX531_EVENT_KICKER);
	writel(0U, sgx + SGX531_EDM_ADDR);
	if (!render) {
		writel(1U, sgx + SGX531_EDM_DSIZE);
		writel(PD10_SGX_EDM_CTRL, sgx + SGX531_EDM_CTRL);
		writel(pd10_sgx_edm_events(0), sgx + SGX531_DMS_CTRL);
	}
	if (render) {
		bool clear = render->scene == PD10_SGX_RENDER3D_CLEAR ||
			     render->scene == PD10_SGX_RENDER3D_EOT_PROBE ||
			     render->scene == PD10_SGX_RENDER3D_EVENT_PROBE ||
			     render->scene >= PD10_SGX_RENDER3D_ROUTE_PROBE;

		pd10_sgx_prepare_3d_registers(sgx, clear,
			render->scene >= PD10_SGX_RENDER3D_PBE_TILE, layout);
		if (s->ht_cur.active) {
			/* Mesa SGX530/531 host-tiled 3D transfer (sgx_frame530.c):
			 * DMS_CTRL pixel tasks = 63 (b4-9), 10x 32 KiB pixel USSE windows,
			 * 1 MiB-aligned client PB, PDS heap base, pixel event PDS & rows. */
			writel((PD10_SGX_DMS_G1 & ~(0x3fU << 4)) | (63U << 4) | 0x06c00000U,
			       sgx + SGX531_DMS_G1);
			for (i = 0; i < 10U; i++)
				writel(pd10_sgx_use_code_base(s->ht_cur.use_base + (i << 15),
							      0x01000000U),
				       sgx + SGX531_USE_CODE_BASE0 + (i * 4U));
			writel(s->ht_cur.pds_base, sgx + SGX531_PDS_EXEC_BASE);
			writel(s->ht_cur.pb_base, sgx + SGX531_BIF_3D_REQ_BASE);
			writel(s->ht_cur.rgn_va, sgx + SGX531_ISP_RGN_BASE);
			writel(0x02000000U, sgx + SGX531_ISP_BGOBJ_ADDR);
			writel(0x300U, sgx + SGX531_ISP_BGOBJ);
			writel(s->ht_cur.bg_depth, sgx + 0x04b8);
			writel(0U, sgx + SGX531_ISP_RENDER);
			writel(s->ht_cur.last_tile, sgx + 0x0410);
			writel(0x000f0100U, sgx + 0x0414);
			writel(s->ht_cur.pixev_off, sgx + SGX531_PIX_EVT_ADDR);
			writel(s->ht_cur.pixev_rows, sgx + 0x0a60);
		} else if (file && render->scene == PD10_SGX_RENDER3D_RED && render->reserved[0]) {
			struct drm_gem_object *ta_obj = drm_gem_object_lookup(file, render->reserved[0]);
			if (ta_obj) {
				struct pd10_sgx_bo *ta_bo = container_of(ta_obj, struct pd10_sgx_bo, base);
				u32 tw = render->reserved[1] ? (render->reserved[1] >> 16) : 64U;
				u32 th = render->reserved[1] ? (render->reserved[1] & 0xffffU) : 64U;
				u32 rgn_off = (tw > 64U || th > 64U) ? 0x20000U : 0x1d000U;
				u32 cols = tw / 16U;
				u32 rows = (th + 15U) / 16U;
				u32 ta_mx = (((cols + 3U) / 4U) + 3U) & ~3U;
				u32 ta_my = (((rows + 3U) / 4U) + 3U) & ~3U;
				u32 n_tiles = (cols > 4U || rows > 4U) ?
					      (16U * ta_mx * ta_my) :
					      (layout ? (layout->cols * layout->rows) : 16U);

				if (ta_bo->mapped && ta_bo->cpu_addr && ta_bo->size >= rgn_off + n_tiles * 12U) {
					u32 ta_va = (u32)ta_bo->node.start;
					u32 ta_base = ta_va & 0x0ff00000U;
					u32 ta_off = ta_va - ta_base;
					u32 *ta_mem = ta_bo->cpu_addr;
					u32 *bg = ta_mem + 0x1c000U / 4U;
					u32 *eot = ta_mem + (0x19000U + PD10_SGX_USE_EOT) / 4U;

					memcpy(ta_mem + (0x19000U + PD10_SGX_USE_EOT) / 4U,
					       s->submit_use_cpu + PD10_SGX_USE_EOT / 4U,
					       0x400U - PD10_SGX_USE_EOT);
					if (render->event_status & 0xff000000U)
						pd10_sgx_stage6_fragment(ta_mem + (0x19000U + PD10_SGX_USE_BG) / 4U,
									 render->event_status);
					if (layout) {
						eot[0] = pd10_sgx_use_limm_lo(0, layout->pitch);
						eot[1] = pd10_sgx_use_limm_hi(layout->pitch) | 0x00800000U;
						eot[4] = pd10_sgx_use_limm_lo(5, layout->extent);
						eot[5] = pd10_sgx_use_limm_hi(layout->extent) | 0x00800000U;
					}
					memcpy(ta_mem + 0x1b000U / 4U, s->submit_pds_cpu, 4096U);
					memset(bg, 0, 17U * sizeof(*bg));
					bg[0] = (3U << 26) | ((ta_off + 0x1b000U + PD10_SGX_PDS_SECONDARY) >> 4);
					bg[1] = 0x10030001U;
					bg[2] = (4U << 26) | ((ta_off + 0x1b000U + PD10_SGX_PDS_BG) >> 4);
					bg[5] = bg[8] = 0x3f800000U;
					bg[9] = 2U;
					bg[11] = pd10_sgx_xy(0, 0);
					bg[13] = pd10_sgx_xy(tw, 0);
					bg[15] = pd10_sgx_xy(0, th);
					bg[12] = bg[14] = bg[16] = 0x3f800000U;
					if (n_tiles > 16U) {
						u32 *rgn = ta_mem + rgn_off / 4U;
						u32 ti, valid = 0U;

						for (ti = 0U; ti < n_tiles; ti++) {
							u32 w0 = rgn[ti * 3U];
							u32 w1 = rgn[ti * 3U + 1U];
							u32 w2 = rgn[ti * 3U + 2U];
							u32 tx = (w0 >> 17) & 0x1ffU;
							u32 ty = (w0 >> 1) & 0x3ffU;

							if ((w0 == 0U && w1 == 0U) || tx >= cols || ty >= rows)
								continue;
							rgn[valid * 3U] = w0 & ~0x80000000U;
							rgn[valid * 3U + 1U] = w1;
							rgn[valid * 3U + 2U] = w2;
							valid++;
						}
						if (valid == 0U) {
							rgn[0] = 0x98000000U;
							rgn[1] = 0U;
							rgn[2] = 0U;
							valid = 1U;
						} else {
							rgn[(valid - 1U) * 3U] |= 0x80000000U;
						}
						dev_info_once(s->dev,
							      "Stage 6 rgn_compact: %u/%u (expected %u)\n",
							      valid, n_tiles, cols * rows);
					} else {
						ta_mem[rgn_off / 4U + (n_tiles - 1U) * 3U] |= 0x80000000U;
					}
					wmb();
					writel(ta_base, sgx + SGX531_BIF_3D_REQ_BASE);
					writel(ta_va + rgn_off, sgx + SGX531_ISP_RGN_BASE);
					writel(0x02000000U | ((ta_off + 0x1c000U) >> 4),
					       sgx + SGX531_ISP_BGOBJ_ADDR);
					writel(0x300U, sgx + SGX531_ISP_BGOBJ);
					writel(pd10_sgx_use_code_base(ta_va + 0x19000U, 0x01000000U),
					       sgx + SGX531_USE_CODE_BASE0);
					writel(ta_base, sgx + SGX531_PDS_EXEC_BASE);
					writel(ta_off + 0x1b000U, sgx + SGX531_PIX_EVT_ADDR);
					writel(layout ? layout->last : 0x00030003U, sgx + 0x0410U);
				}
				drm_gem_object_put(ta_obj);
			}
		}
		if (irq_ok)
			pd10_sgx_stage6_invalidate(s, sample || quiet);
	}
	writel(PD10_SGX_CLKGATECTL_AUTO, sgx + SGX531_CLKGATECTL);
	writel(PD10_SGX_CLKGATECTL2_AUTO, sgx + SGX531_CLKGATECTL2);
	udelay(20);

	if (render && !sample && !quiet)
		pd10_stage6_trace(s, render->scene, "before-clear");
	if (render && pd10_sgx_bif_capture(s, "pre-kick", &pre)) {
		ret = -EIO;
		goto stop_irq;
	}
	writel(0xffffffffU, sgx + SGX531_EVT_CLEAR);
	writel(render && render->scene == PD10_SGX_RENDER3D_CLEAR_TRIGGER ?
	       PD10_SGX_EVT2_TRIG_3D : 0U, sgx + SGX531_EVT_CLEAR2);
	if (render && !sample && !quiet)
		pd10_stage6_trace(s, render->scene, "after-clear");
	smp_wmb();
	WRITE_ONCE(s->irq_expect, true);
	if (render) {
		ret = irq_ret;
		if (irq_ok) {
			writel(PD10_SGX_EVT_PBE_END, sgx + SGX531_EVT_ENABLE);
			host_mask = readl(sgx + SGX531_EVT_ENABLE);
			writel(1, sgx + SGX531_3D_KICK);
			/* PD10_WAIT_3D_PRE_POST_DUMP */
			if (!quiet)
				dev_warn_ratelimited(s->dev,
					"Stage 6 pre_wait3d: pds_pc=%08x pbe_emit=%08x pbe_sig=%08x/%08x isp_r=%08x rgn=%08x t414=%08x\n",
					readl(sgx + SGX531_PDS_PC_BASE),
					readl(sgx + 0x0908),
					readl(sgx + 0x090c),
					readl(sgx + 0x0910),
					readl(sgx + SGX531_ISP_RENDER),
					readl(sgx + SGX531_ISP_RGN_BASE),
					readl(sgx + 0x0414));
			ret = pd10_sgx_wait_3d(s, render, !!layout);
			if (ret) {
				dev_warn_ratelimited(s->dev,
					"Stage 6 post_wait3d: ret=%d irq=%u evt=%08x pds_pc=%08x pbe_emit=%08x pbe_sig=%08x/%08x isp_r=%08x rgn=%08x t414=%08x\n",
					ret, render->irq_hits, render->event_status,
					readl(sgx + SGX531_PDS_PC_BASE),
					readl(sgx + 0x0908),
					readl(sgx + 0x090c),
					readl(sgx + 0x0910),
					readl(sgx + SGX531_ISP_RENDER),
					readl(sgx + SGX531_ISP_RGN_BASE),
					readl(sgx + 0x0414));
			}
			if (ret) {
				/* PD10_FRAME_PBE_DIAG_CAPTURED */
				dev_warn_ratelimited(s->dev,
					"Stage 6 wait_3d_snap: ret=%d irq=%u evt=%08x/%08x pds_pc=%08x pbe_emit=%08x pbe_sig=%08x/%08x isp_r=%08x rgn=%08x\n",
					ret, render->irq_hits, render->event_status,
					readl(sgx + SGX531_EVENT_STATUS2),
					readl(sgx + SGX531_PDS_PC_BASE),
					readl(sgx + 0x0908),
					readl(sgx + 0x090c),
					readl(sgx + 0x0910),
					readl(sgx + SGX531_ISP_RENDER),
					readl(sgx + SGX531_ISP_RGN_BASE));
			}
			waited.status = render->bif_int_stat;
			waited.fault = render->bif_fault;
			if (ret || (!quiet && (!sample || ret != -ETIMEDOUT))) {
				pd10_stage6_trace(s, render->scene, "after-wait");
				dev_info(s->dev, "Stage 6 SCENE=%u ISP_TILE=%u PBE_END=%u IRQ=%u RET=%d\n",
					 render->scene, !!(render->event_status & PD10_SGX_EVT_ISP_TILE),
					 !!(render->event_status & PD10_SGX_EVT_PBE_END), render->irq_hits, ret);
				if (ret)
					dev_warn(s->dev,
						 "Stage 6 pre-reset CLK=%08x EVENT2=%08x ISP_RENDER=%08x ISP_RGN=%08x PDS_PC=%08x PBE_EMIT=%08x PBE_SIG=%08x/%08x MEMREQ=%08x\n",
						 readl(sgx + SGX531_CLKGATESTATUS),
						 readl(sgx + SGX531_EVENT_STATUS2),
						 readl(sgx + SGX531_ISP_RENDER),
						 readl(sgx + SGX531_ISP_RGN_BASE),
						 readl(sgx + SGX531_PDS_PC_BASE),
						 readl(sgx + 0x04ec), /* PIXELBE_EMIT */
						 readl(sgx + 0x0308), /* PIXELBE_SIG01 */
						 readl(sgx + 0x030c), /* PIXELBE_SIG02 */
						 readl(sgx + SGX531_BIF_MEM_REQ));
			}
		}
	} else {
		writel(PD10_SGX_EVT_SW_EVENT, sgx + SGX531_EVT_ENABLE);
		writel(1U, sgx + SGX531_EVENT_KICK2);
		for (poll = 0; poll < 2000; poll++) {
			if (atomic_read(&s->irq_sw_hits) > 0)
				break;
			udelay(10);
		}
		udelay(20);
		args->irq_hits = (u32)atomic_read(&s->irq_sw_hits);
		args->bif_int_stat = readl(sgx + SGX531_BIF_INT_STAT);
		args->bif_fault = readl(sgx + SGX531_BIF_FAULT);
		ret = (args->irq_hits > 0U &&
		       pd10_sgx_bif_fault_clean(args->bif_int_stat)) ? 0 : -EIO;
	}
stop_irq:
	dma_rmb();
	writel(0U, sgx + SGX531_EVT_ENABLE);
	writel(0xffffffffU, sgx + SGX531_EVT_CLEAR);
	(void)readl(sgx + SGX531_EVT_ENABLE);
	WRITE_ONCE(s->irq_expect, false);
	if (irq_ok)
		free_irq(s->irq, s);
	s->sgx_base = NULL;
	if (render) {
		WRITE_ONCE(s->trace_render, false);
		if (!pd10_sgx_drain_reads(sgx)) {
			dev_warn(s->dev, "Stage 6 SCENE=%u BIF_DRAIN=TIMEOUT\n", render->scene);
			ret = -EBUSY;
		}
		pd10_sgx_bif_capture(s, "pre-reset", &final);
		if (s->bif_first_phase) {
			render->bif_int_stat = s->bif_first.status;
			render->bif_fault = s->bif_first.fault;
			pd10_sgx_report_fault(s, render->scene, target_va);
			ret = -EIO;
		}
		if (ret || (!quiet && (!sample || ret != -ETIMEDOUT)))
			dev_info(s->dev, "Stage 6 BIF SCENE=%u PRE=%08x/%08x IRQ_SEEN=%u IRQ_BIF=%08x/%08x WAIT=%08x/%08x FINAL=%08x/%08x EDM_ENABLE=%08x EDM_CTRL=%08x PIX=%08x/%08x/%08x HOST=%08x ISP=%08x RGN=%08x RET=%d\n",
				 render->scene, pre.status, pre.fault, s->bif_irq_seen,
				 s->bif_irq.status, s->bif_irq.fault, waited.status, waited.fault,
				 final.status, final.fault,
				 readl(sgx + SGX531_DMS_CTRL), readl(sgx + SGX531_EDM_CTRL),
				 readl(sgx + SGX531_PIX_EVT_ADDR), readl(sgx + 0x0a60),
				 readl(sgx + SGX531_PIX_EVT_CFG), host_mask,
				 readl(sgx + SGX531_ISP_RENDER), readl(sgx + SGX531_ISP_RGN_BASE), ret);
	}

	writel(0U, sgx + SGX531_DMS_CTRL);
	writel(0U, sgx + SGX531_EDM_ADDR);
	writel(0U, sgx + SGX531_EDM_DSIZE);
	writel(0U, sgx + SGX531_EDM_CTRL);
	writel(0U, sgx + SGX531_EVENT_KICKER);
	writel(0U, sgx + SGX531_PDS_EXEC_BASE);
	writel(0U, sgx + SGX531_USE_CODE_BASE15);
	writel(0U, sgx + SGX531_CLKGATECTL);
	writel(0U, sgx + SGX531_CLKGATECTL2);
reset_gpu:
	writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
	(void)readl(sgx + SGX531_SOFT_RESET);
	udelay(30);
	writel(0U, sgx + SGX531_BIF_DIR_BASE0);
	writel(0U, sgx + SGX531_SOFT_RESET);
	udelay(20);
	writel(0U, sgx + SGX531_CLKGATECTL);
	writel(0U, sgx + SGX531_CLKGATECTL2);
	for (poll = 0; poll < 100; poll++) {
		if (readl(mm2 + MMSYS2_MFG_IDLE) & 0x1U)
			break;
		udelay(10);
	}

	writel(0x000000ffU, gdc + GDC_08);
	writel(1U, gdc + GDC_04);
	writel(0U, gdc + GDC_04);
	writel(gdc_50_old, gdc + GDC_50);
	writel(gdc_5c_old, gdc + GDC_5C);
	writel(l3_70_old, larb3 + LARB3_OSTD_EN);
	writel(l3_74_old, larb3 + LARB3_BWL_EN);

out_mm2:
	if (mm2_504_en)
		writel(mm2_504_old, mm2 + MMSYS2_MFG_CK_SEL);
	if (mm2_400_en)
		writel(mm2_400_old, mm2 + MMSYS2_MFG_CTL);
	clk_bulk_disable_unprepare(PD10_SGX_NCLKS, s->clks);
	return ret;
}

static int pd10_sgx_ioctl_submit(struct drm_device *drm, void *data,
				 struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct drm_pd10_sgx_submit *args = data;
	struct drm_gem_object *obj;
	struct pd10_sgx_bo *bo;
	u32 target_va;
	int ret;

	if (args->reserved != 0U || args->dword_count == 0U ||
	    args->dword_count > PD10_SGX_SUBMIT_MAX_DWORDS ||
	    (args->out_offset & 3U) != 0U || args->pattern > PD10_SGX_PAT_TRIANGLE)
		return -EINVAL;

	obj = drm_gem_object_lookup(file, args->out_handle);
	if (!obj)
		return -ENOENT;
	bo = container_of(obj, struct pd10_sgx_bo, base);
	if (!bo->mapped || args->out_offset >= bo->size ||
	    (size_t)args->dword_count * 4U > bo->size - args->out_offset) {
		drm_gem_object_put(obj);
		return -EINVAL;
	}
	target_va = (u32)bo->node.start + args->out_offset;

	if (mutex_lock_interruptible(&s->hw_lock)) {
		drm_gem_object_put(obj);
		return -ERESTARTSYS;
	}
	if (s->front == obj || s->quarantine == obj)
  ret = -EBUSY;
 else {
  bo->generation++;
  ret = pd10_sgx_run_hw(s, target_va, args, NULL, NULL, NULL);
 }
	mutex_unlock(&s->hw_lock);
	drm_gem_object_put(obj);
	return ret;
}

struct pd10_job {
 struct work_struct work;
 struct completion done;
 struct drm_device *drm;
 struct drm_gem_object *out,*in;
 struct pd10_scene scene;
 struct pd10_wait status;
 u64 generation;
 int result;
};
struct pd10_ctx {
 bool active;
 u32 submitted_fence;
 u32 completed_fence;
 u32 fault_count;
 u32 last_bif_stat;
 u32 last_bif_fault;
};

struct pd10_client {
 struct mutex lock;
 struct workqueue_struct *wq;
 u32 next;
 struct pd10_job job[2];
 struct pd10_ctx ctx[PD10_SGX_CTX_MAX];
};

static int pd10_draw(struct drm_device *drm, struct drm_pd10_sgx_render3d *args,
                     struct drm_file *file, const struct pd10_sgx_triangle *tri,
                     struct pd10_sgx_frame *frame, struct pd10_job *job)
{
 struct pd10_sgx_probe *s = drm->dev_private;
 struct drm_gem_object *obj;
	struct pd10_sgx_bo *bo;
	dma_addr_t pb_dma;
	u32 *pb, i, colour;
	bool single_tile = args->scene >= PD10_SGX_RENDER3D_PBE_TILE;
	struct pd10_frame_layout layout;
	struct pd10_sgx_frame clear_frame;
	struct drm_gem_object *src = NULL;
	u32 texture_va = 0;
	u32 pb_bytes = PD10_SGX_PB_BYTES, target_bytes = PD10_SGX_RENDER3D_BYTES;
	bool has_ta_layout = false;
	int ret = -EINVAL;

	if (frame) {
		if (!pd10_layout(&layout, frame->width, frame->height))
			return -EINVAL;
		if (!job && !frame->flags && frame->width <= 128 && frame->height <= 96)
			pd10_frame_compact(&layout);
		pb_bytes = layout.bytes;
		target_bytes = layout.target_bytes;
	} else if (args->scene == PD10_SGX_RENDER3D_RED && args->reserved[1]) {
		u32 tw = args->reserved[1] >> 16;
		u32 th = args->reserved[1] & 0xffffU;

		if (!pd10_layout(&layout, tw, th))
			return -EINVAL;
		has_ta_layout = true;
		target_bytes = tw * th * 4U;
		if (!args->reserved[0]) {
			memset(&clear_frame, 0, sizeof(clear_frame));
			clear_frame.version = PD10_SGX_ABI;
			clear_frame.width = tw;
			clear_frame.height = th;
			clear_frame.background = args->event_status & 0xffffffU;
			pb_bytes = layout.bytes;
			frame = &clear_frame;
		}
	}

	if (args->scene > PD10_SGX_RENDER3D_CONTROL ||
	    (args->reserved[1] && !has_ta_layout) ||
	    (args->scene != PD10_SGX_RENDER3D_RED &&
	     args->reserved[0] > ((args->scene == PD10_SGX_RENDER3D_IN0 ||
				   args->scene == PD10_SGX_RENDER3D_IN1) ? 15U :
				  args->scene == PD10_SGX_RENDER3D_CAL ? 3U :
				  args->scene == PD10_SGX_RENDER3D_FLAGS ? 4U : 0U)))
		return -EINVAL;
	if (s->core_id != 0x01160000U || s->core_rev != 0x00010100U ||
	    !s->submit_pt_cpu || !s->submit_pds_cpu || !s->submit_use_cpu)
		return -ENODEV;

	if (job) {
  obj=job->out;
  drm_gem_object_get(obj);
 } else {
  obj = drm_gem_object_lookup(file, args->out_handle);
 }
	if (!obj)
		return -ENOENT;
	bo = container_of(obj, struct pd10_sgx_bo, base);
	if (!bo->mapped || bo->size < target_bytes)
		goto out_put;
	if (frame && (frame->flags & PD10_FRAME_TEXTURE)) {
		struct pd10_sgx_bo *tex;

		if (job) {
   src=job->in;
   drm_gem_object_get(src);
  } else src = drm_gem_object_lookup(file, frame->texture_handle);
		if (!src || src == obj)
			goto out_put;
		tex = container_of(src, struct pd10_sgx_bo, base);
		if (!tex->mapped || tex->size < frame->width * frame->height * 4U)
			goto out_put;
		texture_va = (u32)tex->node.start;
	}
	if (mutex_lock_interruptible(&s->hw_lock)) {
		ret = -ERESTARTSYS;
		goto out_put;
	}
	if (s->front==obj || s->quarantine==obj || (job && s->queue_fault)) {
  ret=-EBUSY;
  goto out_unlock;
 }
 bo->generation++;
 if(job) job->generation=bo->generation;
 ret = -ENOMEM;
 if (!s->pb_cpu || s->pb_size < pb_bytes) {
  u32 *new_pb = dma_alloc_coherent(s->dev, pb_bytes, &pb_dma, GFP_KERNEL);
  if (!new_pb)
   goto out_unlock;
  if (!pd10_sgx_bif_dir_aligned(pb_dma) ||
      !pd10_sgx_bif_dir_aligned((u64)pb_dma + pb_bytes - 4096U)) {
   dma_free_coherent(s->dev, pb_bytes, new_pb, pb_dma);
   goto out_unlock;
  }
  if (s->pb_cpu)
   dma_free_coherent(s->dev, s->pb_size, s->pb_cpu, s->pb_dma);
  s->pb_cpu = new_pb;
  s->pb_dma = pb_dma;
  s->pb_size = pb_bytes;
 }
 pb = s->pb_cpu;
 pb_dma = s->pb_dma;
 ret = 0;

	colour = args->scene == PD10_SGX_RENDER3D_RED ? 0xffff0000U : 0xff00ff00U;
	if (tri)
		colour = 0xff000000U | tri->rgb;
	if (single_tile) {
		u32 *pixels = bo->cpu_addr;

		for (i = 0; i < PD10_SGX_RENDER3D_BYTES / sizeof(*pixels); i++)
			pixels[i] = PD10_SGX_PBE_TILE_FILL;
	} else {
		if(job && (job->scene.flags & PD10_RGB565_OUT))
   memset((u8 *)bo->cpu_addr+1024*600*2,0xa5,target_bytes-1024*600*2);
  else
   memset(bo->cpu_addr, frame ? 0xa5 : 0, target_bytes);
	}
	memset(pb, 0, pb_bytes);
	memset(s->submit_pds_cpu, 0, 4096U);
	memset(s->submit_use_cpu, 0, 4096U);
	pd10_sgx_stage6_pb(pb, colour);
 /* b157 PB words 14/16/18 use the existing SGX531 XY encoder (X in [31:16], +area winding). */
 if (tri) {
  pb[14] = pd10_sgx_xy(tri->xy[2], tri->xy[3]);
  pb[16] = pd10_sgx_xy(tri->xy[0], tri->xy[1]);
  pb[18] = pd10_sgx_xy(tri->xy[4], tri->xy[5]);
 }
	pd10_sgx_stage6_pds(s->submit_pds_cpu);
	pd10_sgx_stage6_use(s->submit_use_cpu, (u32)bo->node.start, colour);
	if (frame) {
		pd10_frame_state(pb, s->submit_use_cpu, &layout, frame);
		pd10_material(pb, s->submit_pds_cpu, s->submit_use_cpu, frame, texture_va);
  if(job && !pd10_scene_build(pb,s->submit_pds_cpu,s->submit_use_cpu,&job->scene)){
   ret=-E2BIG;
   goto out_free;
  }
	}
	if (args->scene == PD10_SGX_RENDER3D_EOT_PROBE)
		pd10_sgx_stage6_eot_probe(s->submit_use_cpu);
	else if (args->scene == PD10_SGX_RENDER3D_EVENT_PROBE)
		pd10_sgx_stage6_event_probe(s->submit_pds_cpu, s->submit_use_cpu);
	else if (args->scene == PD10_SGX_RENDER3D_ROUTE_PROBE)
		pd10_sgx_stage6_route_probe(s->submit_pds_cpu, s->submit_use_cpu);
	else if (args->scene == PD10_SGX_RENDER3D_FLAGS && args->reserved[0])
		pd10_sgx_stage6_bit_probe(s->submit_pds_cpu, s->submit_use_cpu,
					  args->reserved[0] <= 2 ? 4U : 256U,
					  args->reserved[0] & 1U);
	else if (args->scene >= PD10_SGX_RENDER3D_IN0 && args->scene <= PD10_SGX_RENDER3D_CAL)
		pd10_sgx_stage6_pair(s->submit_pds_cpu, s->submit_use_cpu,
				     args->scene, args->reserved[0]);
	else if (args->scene == PD10_SGX_RENDER3D_TASK || args->scene == PD10_SGX_RENDER3D_REGION) {
		u32 *event = s->submit_pds_cpu;

		pd10_sgx_stage6_event_probe(event, s->submit_use_cpu);
		if (args->scene == PD10_SGX_RENDER3D_TASK)
			event[pd10_sgx_pds_word(1, 0)] = 0x18000000U; /* same third operand as scene 10, no emit */
		else
			dev_info(s->dev, "Stage 6 REGION CLEAR=1 HEADER=%08x/%08x/%08x BG=%08x PDS=%08x\n",
				 pb[PD10_SGX_PB_HEADERS / 4], pb[PD10_SGX_PB_HEADERS / 4 + 1],
				 pb[PD10_SGX_PB_HEADERS / 4 + 2], pb[PD10_SGX_PB_BG / 4], event[0]);
	} else if (single_tile)
		pd10_sgx_stage6_pbe_tile(s->submit_pds_cpu, s->submit_use_cpu, args->scene);
	else if (args->scene >= PD10_SGX_RENDER3D_BIT3_SET)
		pd10_sgx_stage6_bit_probe(s->submit_pds_cpu, s->submit_use_cpu,
			args->scene <= PD10_SGX_RENDER3D_BIT3_CLEAR ? 8U : 2U,
			args->scene == PD10_SGX_RENDER3D_BIT3_SET ||
			args->scene == PD10_SGX_RENDER3D_BIT1_SET);
	for (i = 0; i < pb_bytes; i += 4096U)
		s->submit_pt_cpu[pd10_sgx_bif_pt_index(PD10_SGX_PB_VA + i)] =
			pd10_sgx_bif_entry(pb_dma + i);

	if (frame && !job && !has_ta_layout)
		dev_info(s->dev,
			 "Stage 6 BIF FRAME %ux%u STREAM=%x RGN=%x PB_BYTES=%u LAST=%08x PITCH=%u EXTENT=%08x\n",
			 frame->width, frame->height, layout.streams, layout.headers,
			 layout.bytes, layout.last, layout.pitch, layout.extent);
	ret = pd10_sgx_run_hw(s, (u32)bo->node.start, NULL, args, (frame || has_ta_layout) ? &layout : NULL, file);
	if (frame && ret)
		dev_warn_ratelimited(s->dev,
			"Stage 6 FRAME_ERR %ux%u FLAGS=%x RET=%d IRQ=%u EVT=%08x BIF=%08x/%08x\n",
			frame->width, frame->height, frame->flags, ret,
			args->irq_hits, args->event_status, args->bif_int_stat, args->bif_fault);
 if (!ret && tri && !args->irq_hits)
  ret = -EIO;
 if(job && !ret && (job->scene.flags & PD10_RGB565_OUT)){
  dma_rmb();
  if(memchr_inv((u8 *)bo->cpu_addr+1024*600*2,0xa5,target_bytes-1024*600*2))
   ret=-EIO;
 }
 if(job && (ret || args->bif_fault || (args->bif_int_stat&0x3fff))){
  ret=-EIO;
  s->queue_fault=true;
 }
 s->stats.jobs++;
 s->stats.failures += !!ret;
 s->stats.last_irq = args->irq_hits;
	if (frame) {
		frame->irq = args->irq_hits;
		frame->event = args->event_status;
		frame->bif_status = args->bif_int_stat;
		frame->bif_fault = args->bif_fault;
	} else if (args->scene <= PD10_SGX_RENDER3D_GREEN || args->scene == PD10_SGX_RENDER3D_PBE_TILE) {
		u32 *pds = s->submit_pds_cpu;
		u32 *use = s->submit_use_cpu;
		u32 *region = pb + PD10_SGX_PB_HEADERS / 4;
		u32 *eot = use + PD10_SGX_USE_EOT / 4;
		u32 shift = single_tile ? 10 : 0;
		u32 *stream = pb + PD10_SGX_PB_STREAMS / 4;

		dev_info(s->dev, "Stage 6 STATE SCENE=%u STREAM=%08x/%08x/%08x EOT_R0_R4_R5_R6_R7=%08x/%08x/%08x/%08x/%08x\n",
			 args->scene, stream[0], stream[1], stream[2], eot[shift],
			 eot[shift + 2], eot[shift + 4], eot[shift + 6], eot[shift + 8]);

		dev_info(s->dev, "Stage 6 JOB SCENE=%u TARGET_VA=%08x BG=%08x/%08x PDS=%08x/%08x/%08x MASK=%08x/%08x PBE=%08x/%08x/%08x/%08x\n",
			 args->scene, (u32)bo->node.start, pb[PD10_SGX_PB_BG / 4],
			 pb[PD10_SGX_PB_BG / 4 + 1], pds[0], pds[1], pds[2], pds[6], pds[7],
			 eot[shift + 10], eot[shift + 11], eot[shift + 12], eot[shift + 13]);
		if (!single_tile && args->scene != PD10_SGX_RENDER3D_CLEAR)
			for (i = 0; i < 16; i += 4)
				dev_info(s->dev, "Stage 6 RGN SCENE=%u FIRST=%u XY_STREAM=%08x/%08x,%08x/%08x,%08x/%08x,%08x/%08x\n",
					 args->scene, i, region[3*i], region[3*i+1], region[3*i+3], region[3*i+4],
					 region[3*i+6], region[3*i+7], region[3*i+9], region[3*i+10]);
	}
	if (args->scene == PD10_SGX_RENDER3D_ROUTE_PROBE) {
		u32 *markers = pb + PD10_SGX_PB_ROUTE_MARKERS / 4;

		dma_rmb();
		dev_info_ratelimited(s->dev,
			"Stage 6 PDS_ROUTE PTOFF=%08x EOT=%08x DEFAULT=%08x EXPECTED=%08x\n",
			READ_ONCE(markers[0]), READ_ONCE(markers[1]),
			READ_ONCE(markers[2]), PD10_SGX_EOT_MARKER);
	}
	if (args->scene >= PD10_SGX_RENDER3D_IN0 && args->scene <= PD10_SGX_RENDER3D_REGION) {
		u32 *slots = pb + PD10_SGX_PB_ROUTE_MARKERS / 4;

		dma_rmb();
		if (args->scene >= PD10_SGX_RENDER3D_TASK ||
		    (args->scene == PD10_SGX_RENDER3D_FLAGS && args->reserved[0]))
			args->reserved[1] = READ_ONCE(pb[PD10_SGX_PB_EOT_MARKER / 4]) == PD10_SGX_EOT_MARKER;
		else
			for (i = 0; i < 4; i++)
				if (READ_ONCE(slots[i]) == PD10_SGX_EOT_MARKER)
					args->reserved[1] |= BIT(i);
	} else if (args->scene == PD10_SGX_RENDER3D_EOT_PROBE ||
	    args->scene == PD10_SGX_RENDER3D_EVENT_PROBE ||
	    (args->scene >= PD10_SGX_RENDER3D_BIT3_SET &&
	     args->scene != PD10_SGX_RENDER3D_NO_MARKER)) {
		u32 marker;

		dma_rmb();
		marker = READ_ONCE(pb[PD10_SGX_PB_EOT_MARKER / 4]);
		dev_info(s->dev,
			"Stage 6 %s_MARKER=%08x EXPECTED=%08x SEEN=%u SCENE=%u\n",
			args->scene == PD10_SGX_RENDER3D_EOT_PROBE ? "EOT" :
			args->scene == PD10_SGX_RENDER3D_EVENT_PROBE ? "PIXEL_EVENT" :
			single_tile ? "PBE_TILE" : "BIT",
			marker, PD10_SGX_EOT_MARKER, marker == PD10_SGX_EOT_MARKER,
			args->scene);
	}
	for (i = 0; i < pb_bytes; i += 4096U)
		s->submit_pt_cpu[pd10_sgx_bif_pt_index(PD10_SGX_PB_VA + i)] = 0;
	dma_wmb();
	if (ret)
		dev_warn_ratelimited(s->dev,
			"Stage 6 scene=%u ret=%d irq=%u event=%08x BIF=%08x/%08x PDS_PC=%08x PBE_EMIT=%08x ISP_R=%08x RGN=%08x T414=%08x\n",
			args->scene, ret, args->irq_hits, args->event_status,
			args->bif_int_stat, args->bif_fault,
			readl(s->sgx + SGX531_PDS_PC_BASE), readl(s->sgx + 0x0908),
			readl(s->sgx + SGX531_ISP_RENDER), readl(s->sgx + SGX531_ISP_RGN_BASE),
			readl(s->sgx + 0x0414));
out_free:
out_unlock:
	mutex_unlock(&s->hw_lock);
out_put:
	if (src)
		drm_gem_object_put(src);
	drm_gem_object_put(obj);
	return ret;
}


static int pd10_sgx_ioctl_render3d(struct drm_device *drm, void *data, struct drm_file *file)
{
 return pd10_draw(drm, data, file, NULL, NULL, NULL);
}

static int pd10_frame(struct drm_device *drm, void *data, struct drm_file *file)
{
	struct pd10_sgx_frame *f = data;
	const u32 *v = f->triangle.xy;
	struct drm_pd10_sgx_render3d r = {
		.out_handle = f->triangle.handle, .scene = PD10_SGX_RENDER3D_RED
	};
	unsigned int i;

	if (f->reserved || f->alpha > 255 || (f->flags & ~(PD10_FRAME_BLEND | PD10_FRAME_TEXTURE)) ||
	    !!(f->flags & PD10_FRAME_TEXTURE) != !!f->texture_handle ||
	    f->version != PD10_SGX_ABI || f->background > 0xffffffU ||
	    f->triangle.rgb > 0xffffffU || f->width > 1024 || f->height > 600)
		return -EINVAL;
	for (i = 0; i < 6; i += 2)
		if (v[i] > f->width || v[i+1] > f->height)
			return -EINVAL;
	if (((int)v[2]-(int)v[0])*((int)v[5]-(int)v[1]) >=
	    ((int)v[4]-(int)v[0])*((int)v[3]-(int)v[1]))
		return -EINVAL;
	return pd10_draw(drm, &r, file, &f->triangle, f, NULL);
}

static int pd10_batch(struct drm_device *drm, void *data, struct drm_file *file)
{
 struct pd10_sgx_batch *b = data;
 unsigned int i, j;
 int ret;

 if (b->version != PD10_SGX_ABI || b->reserved || !b->count ||
     b->count > PD10_SGX_BATCH_MAX)
  return -EINVAL;
 b->completed = 0;
 for (i = 0; i < b->count; i++) {
  const u32 *v = b->jobs[i].xy;
  if (b->jobs[i].rgb > 0xffffffU)
   return -EINVAL;
  for (j = 0; j < 6; j++)
   if (v[j] > 64)
    return -EINVAL;
  /* Only the winding tested by Stage 6. */
  if (((int)v[2]-v[0]*1LL)*((int)v[5]-v[1]*1LL) >=
      ((int)v[4]-v[0]*1LL)*((int)v[3]-v[1]*1LL))
   return -EINVAL;
 }
 for (i = 0; i < b->count; i++) {
  struct drm_pd10_sgx_render3d r = {
   .out_handle = b->jobs[i].handle, .scene = PD10_SGX_RENDER3D_RED
  };
  ret = pd10_draw(drm, &r, file, &b->jobs[i], NULL, NULL);
  if (ret)
   return ret;
  b->completed++;
 }
 return 0;
}

static int pd10_upload(struct drm_device *drm, void *data, struct drm_file *file)
{
 struct pd10_sgx_probe *s = drm->dev_private;
 struct pd10_sgx_upload *a = data;
 struct drm_gem_object *obj;
 struct pd10_sgx_bo *bo;
 void *buf;
 int ret = -EINVAL;

 if (a->version != PD10_SGX_ABI || !a->size || a->size > PD10_SGX_BO_MAX_SIZE)
  return -EINVAL;
 obj = drm_gem_object_lookup(file, a->handle);
 if (!obj)
  return -ENOENT;
 bo = container_of(obj, struct pd10_sgx_bo, base);
 if (bo->cpu_addr && a->offset < bo->size && a->size <= bo->size - a->offset) {
  buf = vmemdup_user(u64_to_user_ptr(a->user_ptr), a->size);
  if (IS_ERR(buf)) {
   ret = PTR_ERR(buf);
  } else {
   mutex_lock(&s->hw_lock);
   if (s->front==obj || s->quarantine==obj) {
    mutex_unlock(&s->hw_lock);
    kvfree(buf);
    drm_gem_object_put(obj);
    return -EBUSY;
   }
   bo->generation++;
   memcpy((u8 *)bo->cpu_addr + a->offset, buf, a->size);
   dma_wmb();
   mutex_unlock(&s->hw_lock);
   kvfree(buf);
   ret = 0;
  }
 }
 drm_gem_object_put(obj);
 return ret;
}

static int pd10_caps(struct drm_device *drm, void *data, struct drm_file *file)
{
 struct pd10_sgx_caps *c = data;
 struct pd10_sgx_probe *s = drm->dev_private;

 if (c->version != PD10_SGX_ABI)
  return -EINVAL;
 *c = (struct pd10_sgx_caps){ PD10_SGX_ABI, 0, 64, PD10_SGX_BATCH_MAX };
 if (s->core_id == 0x01160000 && s->core_rev == 0x10100 && s->submit_pt_cpu)
  c->flags = PD10_SGX_CAP_TRI64 | PD10_SGX_CAP_FRAME | PD10_CAP_SCENE |
             PD10_CAP_CTX_QUEUE | PD10_CAP_RECOVERY | PD10_CAP_SHADER_SUBMIT |
             PD10_CAP_MESA_WINSYS | PD10_CAP_PRIME_SCANOUT;
 return 0;
}

static int pd10_stats(struct drm_device *drm, void *data, struct drm_file *file)
{
 struct pd10_sgx_probe *s = drm->dev_private;
 struct pd10_sgx_stats *st = data;

 if (st->version != PD10_SGX_ABI)
  return -EINVAL;
 mutex_lock(&s->hw_lock);
 *st = s->stats;
 st->version = PD10_SGX_ABI;
 mutex_unlock(&s->hw_lock);
 return 0;
}

static int pd10_sgx_ioctl_bo_read(struct drm_device *drm, void *data,
				  struct drm_file *file)
{
	struct drm_pd10_sgx_bo_read *args = data;
	struct drm_gem_object *obj;
	struct pd10_sgx_bo *bo;
	int ret = 0;

	if (args->reserved != 0U || args->size == 0U)
		return -EINVAL;
	obj = drm_gem_object_lookup(file, args->handle);
	if (!obj)
		return -ENOENT;
	bo = container_of(obj, struct pd10_sgx_bo, base);
	if (!bo->cpu_addr || args->offset >= bo->size ||
	    args->size > bo->size - args->offset) {
		drm_gem_object_put(obj);
		return -EINVAL;
	}
	rmb();
	if (copy_to_user(u64_to_user_ptr(args->user_ptr),
			 (const u8 *)bo->cpu_addr + args->offset, args->size))
		ret = -EFAULT;
	drm_gem_object_put(obj);
	return ret;
}

static void pd10_work(struct work_struct *work)
{
 struct pd10_job *j=container_of(work,struct pd10_job,work);
 struct pd10_scene *a=&j->scene;
 struct pd10_sgx_frame f={
  .version=PD10_SGX_ABI,.width=1024,.height=600,.background=a->background,
  .flags=j->in?PD10_FRAME_TEXTURE:0,.texture_handle=a->texture
 };
 struct drm_pd10_sgx_render3d r={.scene=PD10_SGX_RENDER3D_RED};
 ktime_t start=ktime_get();

 j->result=pd10_draw(j->drm,&r,NULL,&f.triangle,&f,j);
 j->status=(struct pd10_wait){.ticket=a->ticket,.irq=f.irq,.bif=f.bif_status,
  .fault=f.bif_fault,.elapsed_us=ktime_us_delta(ktime_get(),start)};
 complete_all(&j->done);
}

static int pd10_client_open(struct drm_device *drm,struct drm_file *file)
{
 struct pd10_client *c=kzalloc(sizeof(*c),GFP_KERNEL);
 if(!c) return -ENOMEM;
 mutex_init(&c->lock);
 file->driver_priv=c;
 return 0;
}

static void pd10_drop_job(struct pd10_job *j)
{
 if(j->in) drm_gem_object_put(j->in);
 if(j->out) drm_gem_object_put(j->out);
 memset(j,0,sizeof(*j));
}

/* hw_lock covers both the GPU writer and the complete VSYNC handoff. */
static int pd10_flip_locked(struct pd10_sgx_probe *s,struct drm_file *file,
                            struct pd10_job *j,u32 *seq)
{
 struct pd10_sgx_bo *bo=NULL;
 int ret;
 if(s->lcd_owner && s->lcd_owner!=file) return -EBUSY;
 if(j){
  if(s->queue_fault || s->quarantine || j->result ||
     !(j->scene.flags&PD10_RGB565_OUT)) return -EIO;
  bo=container_of(j->out,struct pd10_sgx_bo,base);
  if(bo->generation!=j->generation || !bo->dma_addr ||
     bo->dma_addr>0x20000000U-1024*600*2) return -EINVAL;
 } else if(!s->front && !s->quarantine) return 0;
 {
  typeof(&pd10_dpi_flip) flip=symbol_get(pd10_dpi_flip);
  if(!flip) return -ENODEV; /* Older Hot-OTA base without DPI extension. */
  ret=flip(bo?(u32)bo->dma_addr:0,seq);
  symbol_put(pd10_dpi_flip);
 }
 if(ret){
  /* Until fb0 has been acknowledged keep BOTH possible scanout BOs alive. */
  if(bo && ret!= -ENODEV && ret!= -EINVAL){
   drm_gem_object_get(j->out);
   s->quarantine=j->out;
   s->lcd_owner=file;
  }
  return ret;
 }
 if(bo) drm_gem_object_get(j->out);
 if(s->front) drm_gem_object_put(s->front);
 if(s->quarantine) drm_gem_object_put(s->quarantine);
 s->quarantine=NULL;
 s->front=bo?j->out:NULL;
 s->lcd_owner=bo?file:NULL;
 return 0;
}

static void pd10_client_close(struct drm_device *drm,struct drm_file *file)
{
 struct pd10_sgx_probe *s=drm->dev_private;
 struct pd10_client *c=file->driver_priv;
 u32 seq;
 if(!c) return;
 if(c->wq) destroy_workqueue(c->wq);
 mutex_lock(&s->hw_lock);
 if(s->lcd_owner==file){
  pd10_flip_locked(s,file,NULL,&seq);
  s->lcd_owner=NULL;
 }
 mutex_unlock(&s->hw_lock);
 pd10_drop_job(&c->job[0]);
 pd10_drop_job(&c->job[1]);
 kfree(c);
}

static int pd10_enqueue(struct drm_device *drm,void *data,struct drm_file *file)
{
 struct pd10_client *c=file->driver_priv;
 struct pd10_scene *a=data;
 struct pd10_job *j;
 u32 ticket;
 int ret=-EBUSY;
 if(!capable(CAP_SYS_ADMIN)) return -EACCES;
 if(!pd10_scene_valid(a)) return -EINVAL;
 mutex_lock(&c->lock);
 if(!c->wq) c->wq=alloc_ordered_workqueue("pd10-scene",0);
 if(!c->wq){ret=-ENOMEM;goto out;}
 ticket=c->next+1;
 if(!ticket){ret=-EOVERFLOW;goto out;}
 j=&c->job[ticket&1];
 if(j->out){
  if(!completion_done(&j->done)) goto out;
  flush_work(&j->work);
  pd10_drop_job(j);
 }
 j->out=drm_gem_object_lookup(file,a->target);
 if(a->texture) j->in=drm_gem_object_lookup(file,a->texture);
 if(!j->out || (a->texture && (!j->in || j->in==j->out))){
  pd10_drop_job(j);
  ret=-ENOENT;
  goto out;
 }
 a->ticket=c->next=ticket;
 j->scene=*a;
 j->drm=drm;
 init_completion(&j->done);
 INIT_WORK(&j->work,pd10_work);
 queue_work(c->wq,&j->work);
 ret=0;
out:
 mutex_unlock(&c->lock);
 return ret;
}

static int pd10_wait_job(struct drm_device *drm,void *data,struct drm_file *file)
{
 struct pd10_client *c=file->driver_priv;
 struct pd10_wait *w=data;
 struct pd10_job *j=&c->job[w->ticket&1];
 int ret=-ENOENT;
 if(!w->ticket || w->timeout_ms>1000) return -EINVAL;
 mutex_lock(&c->lock);
 if(j->scene.ticket==w->ticket){
  ret=-ETIMEDOUT;
  if(wait_for_completion_timeout(&j->done,msecs_to_jiffies(w->timeout_ms))){
   *w=j->status;
   ret=j->result;
  }
 }
 mutex_unlock(&c->lock);
 return ret;
}

static int pd10_present_job(struct drm_device *drm,void *data,struct drm_file *file)
{
 struct pd10_client *c=file->driver_priv;
 struct pd10_sgx_probe *s=drm->dev_private;
 struct pd10_present *p=data;
 struct pd10_job *j=p->ticket?&c->job[p->ticket&1]:NULL;
 int ret=-EAGAIN;
 if(!capable(CAP_SYS_ADMIN)) return -EACCES;
 mutex_lock(&c->lock);
 if(!j || (j->scene.ticket==p->ticket && try_wait_for_completion(&j->done))){
  mutex_lock(&s->hw_lock);
  ret=pd10_flip_locked(s,file,j,&p->sequence);
  mutex_unlock(&s->hw_lock);
 }
 mutex_unlock(&c->lock);
 return ret;
}

static int pd10_sgx_ioctl_ta_submit(struct drm_device *drm, void *data,
				    struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct drm_pd10_sgx_ta_submit *args = data;
	struct drm_gem_object *obj;
	struct pd10_sgx_bo *bo;
	void __iomem *sgx = s->sgx;
	void __iomem *mm2 = s->mm2;
	void __iomem *larb3 = s->larb3;
	void __iomem *gdc = s->gdc;
	u32 mm2_400_old = 0, mm2_504_old = 0, mm2_400_cur, mm2_504_cur, mm2_518;
	u32 l3_70_old, l3_74_old, l3_mmu, gdc_50_old, gdc_5c_old;
	u32 bo_va, bo_size, bo_end, ev_now = 0, ev2 = 0, memreq = 0, idle = 0, clkstat = 0;
	u32 ev_ta_fl = 0, ev_3d_fl = 0, ev_clr = 0, ev_tpc = 0;
	bool mm2_400_en = false, mm2_504_en = false, irq_ok = false;
	u32 ta_w = 64U, ta_h = 64U, pool_off = 0x20000U, rgn_off = 0x1d000U, tpc_off = 0x1e000U;
	u32 ta_cols, ta_rows, ta_mx, ta_my, mt1, mt2, mt_stride;
	int poll, ret, irq_ret;

	if (args->reserved[0]) {
		ta_w = args->reserved[0] >> 16;
		ta_h = args->reserved[0] & 0xffffU;
		if (ta_w < 64U || ta_w > 1024U || (ta_w & 31U) ||
		    ta_h < 64U || ta_h > 600U)
			return -EINVAL;
		if (ta_w > 64U || ta_h > 64U) {
			pool_off = 0x30000U;
			rgn_off = 0x20000U;
			tpc_off = 0x2a000U;
		}
	}
	if (args->reserved[1] || args->reserved[2] ||
	    (args->request_base & 0x000fffffU) || (args->pds_va & 0xffU) ||
	    (args->use0_va & 0xffU) || (args->use10_va & 0xffU)) {
		dev_info(drm->dev, "ta_submit: bad align/res req=0x%x pds=0x%x u0=0x%x u10=0x%x\n",
			 args->request_base, args->pds_va, args->use0_va, args->use10_va);
		return -EINVAL;
	}
	if (!sgx || !mm2 || !larb3 || !gdc || !s->mmu_pd_cpu || !s->stage4f_ran)
		return -ENODEV;

	obj = drm_gem_object_lookup(file, args->ta_handle);
	if (!obj)
		return -ENOENT;
	bo = container_of(obj, struct pd10_sgx_bo, base);
	if (!bo->mapped || bo->size < pool_off + 768U * 4096U ||
	    bo->size > PD10_SGX_BO_MAX_SIZE) {
		dev_info(drm->dev, "ta_submit: bad bo mapped=%d size=%u need=%u\n",
			 bo->mapped, bo->size, pool_off + 768U * 4096U);
		drm_gem_object_put(obj);
		return -EINVAL;
	}
	bo_va = (u32)bo->node.start;
	bo_size = (u32)bo->size;
	if (bo_va > 0x0f000000U - bo_size) {
		drm_gem_object_put(obj);
		return -EINVAL;
	}
	bo_end = bo_va + bo_size;
	if (args->request_base != (bo_va & 0x0ff00000U) ||
	    args->pds_va >= 0x0f000000U ||
	    !args->use0_va || args->use0_va >= 0x0f000000U ||
	    !args->use10_va || args->use10_va >= 0x0f000000U) {
		drm_gem_object_put(obj);
		return -EINVAL;
	}
	if (mutex_lock_interruptible(&s->hw_lock)) {
		drm_gem_object_put(obj);
		return -ERESTARTSYS;
	}

	dma_wmb();
	ret = clk_bulk_prepare_enable(PD10_SGX_NCLKS, s->clks);
	if (ret)
		goto out_unlock;

	if (s->ap) {
		u16 v = readw(s->ap);

		if ((v & APMIXED_MFG_CK_EN) != APMIXED_MFG_CK_EN)
			writew(v | APMIXED_MFG_CK_EN, s->ap);
	}
	mm2_400_old = readl(mm2 + MMSYS2_MFG_CTL);
	if (s->dt_mmsys2_en && !(mm2_400_old & BIT(2))) {
		writel(mm2_400_old | BIT(2), mm2 + MMSYS2_MFG_CTL);
		mm2_400_en = true;
	}
	mm2_400_cur = readl(mm2 + MMSYS2_MFG_CTL);
	mm2_504_old = readl(mm2 + MMSYS2_MFG_CK_SEL);
	if ((mm2_504_old & 0x7U) == 0U && pd10_sgx_clk_sel_valid(s->dt_clk_sel)) {
		writel((mm2_504_old & ~0x7U) | s->dt_clk_sel, mm2 + MMSYS2_MFG_CK_SEL);
		mm2_504_en = true;
		udelay(20);
	}
	mm2_504_cur = readl(mm2 + MMSYS2_MFG_CK_SEL);
	l3_mmu = readl(larb3 + LARB3_MMU_EN);
	mm2_518 = pd10_sgx_wait_mfg_idle(s, mm2_400_cur, mm2_504_cur, l3_mmu);
	if (!pd10_sgx_stage2b_ready(pd10_sgx_mmio_gate(1, mm2_400_cur, mm2_504_cur),
				    s->valid_id, 1, 1, l3_mmu, mm2_518)) {
		dev_warn_ratelimited(s->dev,
			"sgx gate -EAGAIN: mm2_400=%08x mm2_504=%08x mm2_518=%08x l3_mmu=%08x\n",
			mm2_400_cur, mm2_504_cur, mm2_518, l3_mmu);
		ret = -EAGAIN;
		goto out_mm2;
	}

	l3_70_old = readl(larb3 + LARB3_OSTD_EN);
	l3_74_old = readl(larb3 + LARB3_BWL_EN);
	gdc_50_old = readl(gdc + GDC_50);
	gdc_5c_old = readl(gdc + GDC_5C);
	writel(PD10_SGX_LARB3_OSTD_EN, larb3 + LARB3_OSTD_EN);
	writel(PD10_SGX_LARB3_BWL_EN, larb3 + LARB3_BWL_EN);
	writel(0xffffffffU, gdc + GDC_08);
	writel(PD10_SGX_GDC_MODE_E2, gdc + GDC_50);
	writel(0U, gdc + GDC_0C);
	writel(1U, gdc + GDC_0C);
	writel(1U, gdc + GDC_04);
	writel(0U, gdc + GDC_04);
	writel(0x00000400U, gdc + GDC_5C);

	writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
	udelay(50);
	writel(0U, sgx + SGX531_BIF_CTRL);
	writel(0U, sgx + SGX531_BIF_DIR_BASE0);
	writel(PD10_SGX_MNE_SYSCACHE_BYP, sgx + SGX531_MNE_D00);
	writel((u32)s->mmu_pd_dma, sgx + SGX531_BIF_DIR_BASE0);
	udelay(20);
	writel(PD10_SGX_SOFT_RESET_BIF_UP, sgx + SGX531_SOFT_RESET);
	udelay(20);
	writel(PD10_SGX_BIF_CTRL_INVALDC, sgx + SGX531_BIF_CTRL);
	writel(0U, sgx + SGX531_BIF_CTRL);
	udelay(20);
	for (poll = 0; poll < 100; poll++) {
		if ((readl(sgx + SGX531_BIF_MEM_REQ) & PD10_SGX_BIF_MEM_REQ_MASK) == 0U)
			break;
		udelay(10);
	}
	writel(0U, sgx + SGX531_SOFT_RESET);
	udelay(20);

	atomic_set(&s->irq_ta_hits, 0);
	WRITE_ONCE(s->s4f_irq_evt, 0);
	s->sgx_base = sgx;
	irq_ret = s->irq > 0 ?
		request_irq(s->irq, pd10_sgx_probe_isr, 0, "pd10-sgx-ta", s) : -ENXIO;
	irq_ok = irq_ret == 0;

	writel(PD10_SGX_CLKGATECTL_RUN, sgx + SGX531_CLKGATECTL);
	writel(PD10_SGX_CLKGATECTL2_RUN, sgx + SGX531_CLKGATECTL2);
	udelay(20);
	writel(PD10_SGX_MNE_SYSCACHE_BYP, sgx + SGX531_MNE_D00);
	writel(args->request_base, sgx + SGX531_BIF_TA_REQ_BASE);
	writel(args->request_base, sgx + SGX531_BIF_3D_REQ_BASE);
	writel(args->request_base, sgx + SGX531_BIF_ZLS_REQ_BASE);
	writel(pd10_sgx_use_code_base(args->use0_va, 0x01000000U),
	       sgx + SGX531_USE_CODE_BASE0);
	writel(pd10_sgx_use_code_base(args->use10_va, 0x00000000U),
	       sgx + SGX531_USE_CODE_BASE10);
	writel(args->pds_va, sgx + SGX531_PDS_EXEC_BASE);
	writel(1U, sgx + SGX531_PDS_INV0);
	writel(1U, sgx + SGX531_USE_INVAL);
	writel(PD10_SGX_CLKGATECTL_AUTO, sgx + SGX531_CLKGATECTL);
	writel(PD10_SGX_CLKGATECTL2_AUTO, sgx + SGX531_CLKGATECTL2);
	udelay(20);
	/* Confirmed base init registers from stock libsrv_init.so (0x18d4..0x19fc) */
	writel(0x00000100U, sgx + 0x04e8U);
	writel(0x0000ffffU, sgx + 0x0804U);
	writel(0x0007c000U, sgx + 0x0a00U);
	writel(0x00000001U, sgx + 0x0a6cU);
	writel(0x00000040U, sgx + 0x0abcU);
	writel(0x00000100U, sgx + 0x0b30U);
	writel(0xffffffffU, sgx + SGX531_EVT_CLEAR);
	writel(0xffffffffU, sgx + SGX531_EVT_CLEAR2);
	/* DPM free-list load (sgx531defs.h + SGX530/531 stock §2.1/§2.3: N=768 pages after pool_off) */
	{
		u32 dpm_first = (bo_va + pool_off - args->request_base) >> 12;
		u32 dpm_last = dpm_first + 768U - 1U;
		u32 dpm_prev = (dpm_last - 1U) << 16;

		writel(bo_va, sgx + 0x0618U);                   /* EUR_CR_DPM_TA_ALLOC_PAGE_TABLE_BASE */
		writel((dpm_last << 16) | dpm_first, sgx + 0x061cU); /* EUR_CR_DPM_TA_ALLOC_FREE_LIST */
		writel(dpm_prev, sgx + 0x0648U);                /* EUR_CR_DPM_TA_ALLOC (PREVIOUS) */
		writel(0U, sgx + 0x0638U);                      /* EUR_CR_DPM_START_OF_CONTEXT_PAGES_ALLOCATED */
		writel(768U + 16U, sgx + 0x0620U);              /* EUR_CR_DPM_TA_PAGE_THRESHOLD (N+16) */
		writel(0U, sgx + 0x0614U);                      /* EUR_CR_DPM_PDS_PAGE_THRESHOLD (ZLS<474 -> 0) */
		writel(768U - 477U, sgx + 0x0624U);             /* EUR_CR_DPM_ZLS_PAGE_THRESHOLD (N-477) */
		writel((768U + 16U) | 0x00010000U, sgx + 0x0628U); /* EUR_CR_DPM_TA_GLOBAL_LIST (POLICY|(N+16)) */
		writel(1U, sgx + 0x0684U);                      /* EUR_CR_DPM_TASK_TA_FREE_LOAD */
		for (poll = 0; poll < 2000; poll++) {
			ev_ta_fl = readl(sgx + SGX531_EVENT_STATUS2);
			if (ev_ta_fl & 0x00000001U)
				break;
			udelay(10);
		}
		writel(0x00000001U, sgx + SGX531_EVT_CLEAR2);

		writel(bo_va, sgx + 0x0600U);                   /* EUR_CR_DPM_3D_PAGE_TABLE_BASE */
		writel((dpm_last << 16) | dpm_first, sgx + 0x0604U); /* EUR_CR_DPM_3D_FREE_LIST */
		writel(dpm_prev, sgx + 0x064cU);                /* EUR_CR_DPM_3D (PREVIOUS) */
	}
	writel(0U, sgx + 0x0660U);                      /* EUR_CR_DPM_START_OF_3D_CONTEXT_PAGES_ALLOCATED */
	writel(1U, sgx + 0x0680U);                      /* EUR_CR_DPM_TASK_3D_FREE_LOAD */
	for (poll = 0; poll < 2000; poll++) {
		ev_3d_fl = readl(sgx + SGX531_EVENT_STATUS2);
		if (ev_3d_fl & 0x00000002U)
			break;
		udelay(10);
	}
	writel(0x00000002U, sgx + SGX531_EVT_CLEAR2);

	/* TE / MTE / VDM + DMS vertex partitions (sgx531defs.h + SGX530/531 stock §4 steps 5-6) */
	ta_cols = ta_w / 16U;
	ta_rows = (ta_h + 15U) / 16U;
	if (ta_cols > 4U || ta_rows > 4U) {
		/* Stock 4x4 macrotile layout from MTK SGXAddRenderTarget (sgx-ta.h:223):
		 * 16-MT dimensions align to 4x4 supertiles (mx=16, my=12 for 1024x600). */
		ta_mx = (((ta_cols + 3U) / 4U) + 3U) & ~3U;
		ta_my = (((ta_rows + 3U) / 4U) + 3U) & ~3U;
		mt1 = 0x80000000U | (ta_mx << 22) | ((2U * ta_mx) << 12) | (3U * ta_mx);
		mt2 = (ta_my << 22) | ((2U * ta_my) << 12) | (3U * ta_my);
		mt_stride = ta_mx * ta_my;
	} else {
		ta_mx = ta_cols;
		ta_my = ta_rows;
		mt1 = (ta_mx << 22) | (ta_mx << 12) | ta_mx;
		mt2 = (ta_my << 22) | (ta_my << 12) | ta_my;
		mt_stride = ta_mx * ta_my;
	}
	writel(0U, sgx + 0x0204U);                      /* EUR_CR_TE_AA */
	writel(mt1, sgx + 0x0208U);                     /* EUR_CR_TE_MTILE1 */
	writel(mt2, sgx + 0x020cU);                     /* EUR_CR_TE_MTILE2 */
	writel(((ta_rows - 1U) << 12) | (ta_cols - 1U), sgx + 0x0210U); /* EUR_CR_TE_SCREEN */
	writel(mt_stride, sgx + 0x0214U);               /* EUR_CR_TE_MTILE */
	writel(0x00400000U, sgx + 0x0218U);             /* EUR_CR_TE_PSG */
	writel(bo_va + 0x10100U, sgx + 0x0238U);        /* EUR_CR_VDM_CTRL_STREAM_BASE */
	writel(0x000001a2U, sgx + 0x023cU);             /* EUR_CR_MTE_CTRL (bit 8 NUM_PARTITIONS) */
	writel(bo_va + rgn_off, sgx + 0x021cU);         /* EUR_CR_TE_PSGREGION_BASE */
	writel(bo_va + tpc_off, sgx + 0x0220U);         /* EUR_CR_TE_TPC_BASE */
	writel(0x358637bdU, sgx + 0x0240U);             /* EUR_CR_MTE_WCOMPARE (1e-6f) */
	writel(0x358637bdU, sgx + 0x0244U);             /* EUR_CR_MTE_WCLAMP (1e-6f) */
	writel(((ta_h - 1U) << 12) | (ta_w - 1U), sgx + 0x0248U); /* EUR_CR_MTE_SCREEN */
	writel(0x00000088U, sgx + 0x0250U);             /* EUR_CR_MTE_MULTISAMPLECTL (0.5, 0.5) */
	writel(PD10_SGX_DMS_G1 | 0x08000000U, sgx + SGX531_DMS_G1); /* EUR_CR_DMS_CTRL (4 vertex partitions) */

	/* DPM slot 1 + state/control clear + OTPM inv (SGX530/531 stock §4 steps 8-10) */
	writel(0U, sgx + 0x062cU);                      /* EUR_CR_DPM_STATE_TABLE_BASE (0 on clear) */
	writel(0U, sgx + 0x0634U);                      /* EUR_CR_DPM_CONTROL_TABLE_BASE (0 on clear) */
	writel(0x00000004U, sgx + 0x0630U);             /* EUR_CR_DPM_STATE_CONTEXT_ID (ALLOC=slot 1) */
	writel(0x00000005U, sgx + 0x0630U);             /* EUR_CR_DPM_STATE_CONTEXT_ID (ALLOC|LS=slot 1) */
	writel(0x00000002U, sgx + 0x0694U);             /* EUR_CR_DPM_TASK_STATE_CLEAR */
	writel(0x00000002U, sgx + 0x0698U);             /* EUR_CR_DPM_TASK_CONTROL_CLEAR */
	writel(0x00000001U, sgx + 0x024cU);             /* EUR_CR_MTE_OTPM_OP_CSM_INV */
	for (poll = 0; poll < 2000; poll++) {
		ev_clr = readl(sgx + SGX531_EVENT_STATUS);
		if ((ev_clr & 0x00100240U) == 0x00100240U)
			break;
		udelay(10);
	}
	writel(0x00100240U, sgx + SGX531_EVT_CLEAR);

	writel(0x80000000U, sgx + 0x0224U);             /* EUR_CR_TE_TPCCONTROL_CLEAR */
	for (poll = 0; poll < 2000; poll++) {
		ev_tpc = readl(sgx + SGX531_EVENT_STATUS);
		if (ev_tpc & 0x00000800U)
			break;
		udelay(10);
	}
	writel(0x00000800U, sgx + SGX531_EVT_CLEAR);

	writel(0U, sgx + 0x0274U);                      /* EUR_CR_TE_STATE */
	writel(0x01400000U, sgx + 0x0218U);             /* EUR_CR_TE_PSG (RESTORE|COMPLETEONTERMINATE) */

	dev_info(s->dev,
		 "TA_DPM_LOAD: fl_ta=%08x fl_3d=%08x clr=%08x tpc=%08x dpm700=%08x/%08x/%08x dms=%08x\n",
		 ev_ta_fl, ev_3d_fl, ev_clr, ev_tpc,
		 readl(sgx + 0x0700U), readl(sgx + 0x070cU), readl(sgx + 0x0710U),
		 readl(sgx + SGX531_DMS_G1));

	pd10_sgx_ta_log_bif_map(s, bo_va);
	dev_info(s->dev,
		 "TA_REGS pre: 200=%08x/%08x/%08x/%08x 210=%08x/%08x/%08x/%08x 220=%08x/%08x/%08x/%08x 230=%08x/%08x/%08x/%08x\n",
		 readl(sgx + 0x0200U), readl(sgx + 0x0204U), readl(sgx + 0x0208U), readl(sgx + 0x020cU),
		 readl(sgx + 0x0210U), readl(sgx + 0x0214U), readl(sgx + 0x0218U), readl(sgx + 0x021cU),
		 readl(sgx + 0x0220U), readl(sgx + 0x0224U), readl(sgx + 0x0228U), readl(sgx + 0x022cU),
		 readl(sgx + 0x0230U), readl(sgx + 0x0234U), readl(sgx + 0x0238U), readl(sgx + 0x023cU));
	dev_info(s->dev,
		 "TA_REGS pre6: 600=%08x/%08x/%08x/%08x 610=%08x/%08x/%08x/%08x 620=%08x/%08x/%08x/%08x 630=%08x/%08x/%08x/%08x 648=%08x 64c=%08x bif=%08x/%08x\n",
		 readl(sgx + 0x0600U), readl(sgx + 0x0604U), readl(sgx + 0x0608U), readl(sgx + 0x060cU),
		 readl(sgx + 0x0610U), readl(sgx + 0x0614U), readl(sgx + 0x0618U), readl(sgx + 0x061cU),
		 readl(sgx + 0x0620U), readl(sgx + 0x0624U), readl(sgx + 0x0628U), readl(sgx + 0x062cU),
		 readl(sgx + 0x0630U), readl(sgx + 0x0634U), readl(sgx + 0x0638U), readl(sgx + 0x063cU),
		 readl(sgx + 0x0648U), readl(sgx + 0x064cU),
		 readl(sgx + SGX531_BIF_TA_REQ_BASE), readl(sgx + SGX531_BIF_3D_REQ_BASE));
	dev_info(s->dev,
		 "TA_SUBMIT start: bo=%08x/%u req=%08x pds=%08x use0=%08x use10=%08x\n",
		 bo_va, bo_size, args->request_base, args->pds_va,
		 args->use0_va, args->use10_va);

	writel(0xffffffffU, sgx + SGX531_EVT_CLEAR);
	writel(0xffffffffU, sgx + SGX531_EVT_CLEAR2);
	smp_wmb();
	WRITE_ONCE(s->irq_expect, true);
	ret = irq_ret;
	if (irq_ok) {
		unsigned long ta_timeout = msecs_to_jiffies(40U);

		if (ta_timeout == 0)
			ta_timeout = 1;
		writel(PD10_SGX_EVT_TA_FINISHED, sgx + SGX531_EVT_ENABLE);
		writel(1U, sgx + SGX531_TA_KICK);
		wait_event_timeout(s->irq_wq,
				   atomic_read(&s->irq_ta_hits) != 0 ||
				   (readl(sgx + SGX531_EVENT_STATUS) & PD10_SGX_EVT_TA_TERMINATE) != 0U ||
				   (readl(sgx + SGX531_EVENT_STATUS2) & 0x10U) != 0U ||
				   !pd10_sgx_bif_fault_clean(readl(sgx + SGX531_BIF_INT_STAT)),
				   ta_timeout);
		ev_now = readl(sgx + SGX531_EVENT_STATUS);
		ev2 = readl(sgx + SGX531_EVENT_STATUS2);
		memreq = readl(sgx + SGX531_BIF_MEM_REQ);
		idle = readl(mm2 + MMSYS2_MFG_IDLE);
		clkstat = readl(sgx + SGX531_CLKGATESTATUS);
		args->irq_hits = (u32)atomic_read(&s->irq_ta_hits);
		args->event_status = READ_ONCE(s->s4f_irq_evt) | ev_now;
		args->bif_int_stat = readl(sgx + SGX531_BIF_INT_STAT);
		args->bif_fault = readl(sgx + SGX531_BIF_FAULT);
		if (args->bif_fault || !pd10_sgx_bif_fault_clean(args->bif_int_stat))
			ret = -EIO;
		else
			ret = args->irq_hits ? 0 : -ETIMEDOUT;
	}
	dma_rmb();
	if (ret == -EIO && bo->cpu_addr && bo_size >= 0x10110U) {
		const u32 *vdm_w = (const u32 *)((const u8 *)bo->cpu_addr + 0x10100U);

		dev_info(s->dev, "TA_VDM -EIO: vdm=%08x/%08x/%08x/%08x\n",
			 vdm_w[0], vdm_w[1], vdm_w[2], vdm_w[3]);
	}
	dev_info(s->dev,
		 "TA_SUBMIT done: ret=%d irq=%u event=%08x event2=%08x BIF=%08x/%08x memreq=%08x idle=%08x clkstat=%08x\n",
		 ret, args->irq_hits, args->event_status, ev2,
		 args->bif_int_stat, args->bif_fault, memreq, idle, clkstat);
	dev_info(s->dev,
		 "TA_REGS post: 21c=%08x 220=%08x 238=%08x 23c=%08x mte_scr=%08x bbox=%08x/%08x te_st=%08x mte_sig=%08x/%08x te_sig=%08x/%08x clip=%08x pds_pc=%08x dpm614=%08x dpm630=%08x dpm700=%08x/%08x/%08x dpm724=%08x/%08x dpm734=%08x/%08x dms=%08x use=%08x/%08x pds=%08x\n",
		 readl(sgx + 0x021cU), readl(sgx + 0x0220U),
		 readl(sgx + 0x0238U), readl(sgx + 0x023cU),
		 readl(sgx + 0x0248U),
		 readl(sgx + 0x0228U), readl(sgx + 0x022cU), readl(sgx + 0x0274U),
		 readl(sgx + 0x026cU), readl(sgx + 0x0270U),
		 readl(sgx + 0x02a0U), readl(sgx + 0x02a4U),
		 readl(sgx + 0x0304U),
		 readl(sgx + SGX531_PDS_PC_BASE),
		 readl(sgx + 0x0614U), readl(sgx + 0x0630U),
		 readl(sgx + 0x0700U), readl(sgx + 0x070cU), readl(sgx + 0x0710U),
		 readl(sgx + 0x0724U), readl(sgx + 0x072cU),
		 readl(sgx + 0x0734U), readl(sgx + 0x0738U),
		 readl(sgx + SGX531_DMS_G1),
		 readl(sgx + SGX531_USE_CODE_BASE0),
		 readl(sgx + SGX531_USE_CODE_BASE10),
		 readl(sgx + SGX531_PDS_EXEC_BASE));

	writel(0U, sgx + SGX531_EVT_ENABLE);
	writel(0xffffffffU, sgx + SGX531_EVT_CLEAR);
	(void)readl(sgx + SGX531_EVT_ENABLE);
	WRITE_ONCE(s->irq_expect, false);
	if (irq_ok)
		free_irq(s->irq, s);
	s->sgx_base = NULL;

	writel(PD10_SGX_DMS_G1, sgx + SGX531_DMS_G1);
	writel(0U, sgx + SGX531_USE_CODE_BASE0);
	writel(0U, sgx + SGX531_USE_CODE_BASE10);
	writel(0U, sgx + SGX531_PDS_EXEC_BASE);
	writel(0U, sgx + 0x0250U);
	writel(0U, sgx + 0x023cU);
	writel(0U, sgx + 0x0238U);
	writel(0U, sgx + 0x0220U);
	writel(0U, sgx + 0x021cU);
	writel(0U, sgx + 0x0218U);
	writel(0U, sgx + 0x0214U);
	writel(0U, sgx + 0x0210U);
	writel(0U, sgx + 0x020cU);
	writel(0U, sgx + 0x0208U);
	writel(0U, sgx + 0x0204U);
	writel(0U, sgx + 0x0660U);
	writel(0U, sgx + 0x064cU);
	writel(0U, sgx + 0x0648U);
	writel(0U, sgx + 0x0638U);
	writel(0U, sgx + 0x0634U);
	writel(0U, sgx + 0x0630U);
	writel(0U, sgx + 0x062cU);
	writel(0U, sgx + 0x0628U);
	writel(0U, sgx + 0x0624U);
	writel(0U, sgx + 0x0620U);
	writel(0U, sgx + 0x061cU);
	writel(0U, sgx + 0x0614U);
	writel(0U, sgx + 0x0618U);
	writel(0U, sgx + 0x0604U);
	writel(0U, sgx + 0x0600U);
	writel(0U, sgx + SGX531_BIF_ZLS_REQ_BASE);
	writel(0U, sgx + SGX531_BIF_3D_REQ_BASE);
	writel(0U, sgx + SGX531_BIF_TA_REQ_BASE);
	writel(0U, sgx + SGX531_CLKGATECTL);
	writel(0U, sgx + SGX531_CLKGATECTL2);
	writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
	udelay(30);
	writel(0U, sgx + SGX531_BIF_DIR_BASE0);
	writel(0U, sgx + SGX531_SOFT_RESET);
	udelay(20);
	writel(0U, sgx + SGX531_CLKGATECTL);
	writel(0U, sgx + SGX531_CLKGATECTL2);
	for (poll = 0; poll < 100; poll++) {
		if (readl(mm2 + MMSYS2_MFG_IDLE) & 0x1U)
			break;
		udelay(10);
	}

	writel(0x000000ffU, gdc + GDC_08);
	writel(1U, gdc + GDC_04);
	writel(0U, gdc + GDC_04);
	writel(gdc_50_old, gdc + GDC_50);
	writel(gdc_5c_old, gdc + GDC_5C);
	writel(l3_70_old, larb3 + LARB3_OSTD_EN);
	writel(l3_74_old, larb3 + LARB3_BWL_EN);

out_mm2:
	if (mm2_504_en)
		writel(mm2_504_old, mm2 + MMSYS2_MFG_CK_SEL);
	if (mm2_400_en)
		writel(mm2_400_old, mm2 + MMSYS2_MFG_CTL);
	clk_bulk_disable_unprepare(PD10_SGX_NCLKS, s->clks);
out_unlock:
	mutex_unlock(&s->hw_lock);
	drm_gem_object_put(obj);
	return ret;
}

static int pd10_sgx_ioctl_ctx_create(struct drm_device *drm, void *data,
				     struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct pd10_client *c = file->driver_priv;
	struct drm_pd10_sgx_ctx *args = data;
	u32 i;
	int ret = -ENOSPC;

	if (!c || args->version != PD10_SGX_ABI || args->flags)
		return -EINVAL;
	mutex_lock(&c->lock);
	for (i = 0; i < PD10_SGX_CTX_MAX; i++) {
		if (!c->ctx[i].active) {
			memset(&c->ctx[i], 0, sizeof(c->ctx[i]));
			c->ctx[i].active = true;
			args->ctx_id = i + 1U;
			args->reset_count = READ_ONCE(s->reset_count);
			ret = 0;
			break;
		}
	}
	mutex_unlock(&c->lock);
	return ret;
}

static int pd10_sgx_ioctl_ctx_destroy(struct drm_device *drm, void *data,
				      struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct pd10_client *c = file->driver_priv;
	struct drm_pd10_sgx_ctx *args = data;
	int slot;

	if (!c || args->version != PD10_SGX_ABI || args->flags)
		return -EINVAL;
	slot = pd10_sgx_ctx_slot(args->ctx_id);
	if (slot < 0)
		return -EINVAL;
	mutex_lock(&c->lock);
	if (!c->ctx[slot].active) {
		mutex_unlock(&c->lock);
		return -ENOENT;
	}
	memset(&c->ctx[slot], 0, sizeof(c->ctx[slot]));
	args->reset_count = READ_ONCE(s->reset_count);
	mutex_unlock(&c->lock);
	return 0;
}

static int pd10_sgx_ioctl_wait_fence(struct drm_device *drm, void *data,
				     struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct pd10_client *c = file->driver_priv;
	struct drm_pd10_sgx_wait_fence *args = data;
	int slot;
	int ret = 0;

	if (!c || args->version != PD10_SGX_ABI || args->timeout_ms > 2000U)
		return -EINVAL;
	slot = pd10_sgx_ctx_slot(args->ctx_id);
	if (slot < 0)
		return -EINVAL;
	mutex_lock(&c->lock);
	if (!c->ctx[slot].active) {
		mutex_unlock(&c->lock);
		return -ENOENT;
	}
	args->completed_fence = c->ctx[slot].completed_fence;
	args->reset_count = READ_ONCE(s->reset_count);
	args->bif_int_stat = c->ctx[slot].last_bif_stat;
	args->bif_fault = c->ctx[slot].last_bif_fault;
	if (!pd10_sgx_fence_reached(args->completed_fence, args->fence))
		ret = args->timeout_ms ? -ETIMEDOUT : -EBUSY;
	mutex_unlock(&c->lock);
	return ret;
}

static int pd10_sgx_recover_locked(struct pd10_sgx_probe *s,
				    struct drm_pd10_sgx_recover *args)
{
	void __iomem *sgx = s->sgx;
	void __iomem *mm2 = s->mm2;
	void __iomem *larb3 = s->larb3;
	void __iomem *gdc = s->gdc;
	u32 mm2_400_old = 0, mm2_504_old = 0, mm2_400_cur, mm2_504_cur;
	u32 idle, outstanding;
	bool mm2_400_en = false, mm2_504_en = false;
	int poll, ret;

	lockdep_assert_held(&s->hw_lock);
	if (!sgx || !mm2 || !larb3 || !gdc || !s->mmu_pd_cpu)
		return -ENODEV;

	ret = clk_bulk_prepare_enable(PD10_SGX_NCLKS, s->clks);
	if (ret)
		return ret;

	if (s->ap) {
		u16 v = readw(s->ap);

		if ((v & APMIXED_MFG_CK_EN) != APMIXED_MFG_CK_EN)
			writew(v | APMIXED_MFG_CK_EN, s->ap);
	}
	mm2_400_old = readl(mm2 + MMSYS2_MFG_CTL);
	if (s->dt_mmsys2_en && !(mm2_400_old & BIT(2))) {
		writel(mm2_400_old | BIT(2), mm2 + MMSYS2_MFG_CTL);
		mm2_400_en = true;
	}
	mm2_400_cur = readl(mm2 + MMSYS2_MFG_CTL);
	mm2_504_old = readl(mm2 + MMSYS2_MFG_CK_SEL);
	if ((mm2_504_old & 0x7U) == 0U && pd10_sgx_clk_sel_valid(s->dt_clk_sel)) {
		writel((mm2_504_old & ~0x7U) | s->dt_clk_sel, mm2 + MMSYS2_MFG_CK_SEL);
		mm2_504_en = true;
		udelay(20);
	}
	mm2_504_cur = readl(mm2 + MMSYS2_MFG_CK_SEL);
	if (pd10_sgx_mmio_gate(1, mm2_400_cur, mm2_504_cur) != PD10_SGX_MMIO_OK) {
		ret = -EAGAIN;
		goto out_mm2;
	}

	args->pre_bif_stat = readl(sgx + SGX531_BIF_INT_STAT);
	args->pre_bif_fault = readl(sgx + SGX531_BIF_FAULT);

	writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
	udelay(50);
	writel(0U, sgx + SGX531_BIF_CTRL);
	writel(0U, sgx + SGX531_BIF_DIR_BASE0);
	writel(PD10_SGX_MNE_SYSCACHE_BYP, sgx + SGX531_MNE_D00);
	writel((u32)s->mmu_pd_dma, sgx + SGX531_BIF_DIR_BASE0);
	udelay(20);
	writel(PD10_SGX_SOFT_RESET_BIF_UP, sgx + SGX531_SOFT_RESET);
	udelay(20);
	writel(PD10_SGX_BIF_CTRL_INVALDC, sgx + SGX531_BIF_CTRL);
	writel(0U, sgx + SGX531_BIF_CTRL);
	udelay(20);
	for (poll = 0; poll < 100; poll++) {
		if ((readl(sgx + SGX531_BIF_MEM_REQ) & PD10_SGX_BIF_MEM_REQ_MASK) == 0U)
			break;
		udelay(10);
	}
	writel(0U, sgx + SGX531_SOFT_RESET);
	udelay(20);
	writel(0U, sgx + SGX531_CLKGATECTL);
	writel(0U, sgx + SGX531_CLKGATECTL2);
	for (poll = 0; poll < 500; poll++) {
		idle = readl(mm2 + MMSYS2_MFG_IDLE);
		outstanding = readl(sgx + SGX531_BIF_MEM_REQ);
		if (pd10_sgx_reset_drained(idle, outstanding))
			break;
		udelay(10);
	}

	args->post_core_id = readl(sgx + SGX531_CORE_ID);
	args->post_core_rev = readl(sgx + SGX531_CORE_REV);
	args->post_bif_stat = readl(sgx + SGX531_BIF_INT_STAT);
	args->post_bif_fault = readl(sgx + SGX531_BIF_FAULT);
	args->post_clkstat = readl(sgx + SGX531_CLKGATESTATUS);
	writel(0U, sgx + SGX531_BIF_DIR_BASE0);

	s->reset_count++;
	args->reset_count = s->reset_count;
	ret = pd10_sgx_id_valid(args->post_core_id, args->post_core_rev) &&
	      pd10_sgx_bif_fault_clean(args->post_bif_stat) &&
	      args->post_bif_fault == 0U ? 0 : -EIO;
	if (!ret && !pd10_sgx_reset_drained(idle, outstanding))
		ret = -ETIMEDOUT;
	if (!ret) {
		s->queue_fault = false;
		s->ht_recovery_failed = false;
	}
	dev_info(s->dev,
		 "FAZA2 RECOVER: epoch=%u ret=%d pre_bif=%08x/%08x post_id=%08x/%08x post_bif=%08x/%08x clkstat=%08x idle=%08x memreq=%08x\n",
		 args->reset_count, ret, args->pre_bif_stat, args->pre_bif_fault,
		 args->post_core_id, args->post_core_rev,
		 args->post_bif_stat, args->post_bif_fault, args->post_clkstat, idle, outstanding);

out_mm2:
	if (mm2_504_en)
		writel(mm2_504_old, mm2 + MMSYS2_MFG_CK_SEL);
	if (mm2_400_en)
		writel(mm2_400_old, mm2 + MMSYS2_MFG_CTL);
	clk_bulk_disable_unprepare(PD10_SGX_NCLKS, s->clks);
	return ret;
}

static int pd10_sgx_ioctl_recover(struct drm_device *drm, void *data,
				  struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct drm_pd10_sgx_recover *args = data;
	int ret;

	(void)file;
	if (!capable(CAP_SYS_ADMIN))
		return -EACCES;
	if (args->version != PD10_SGX_ABI || args->flags)
		return -EINVAL;
	if (mutex_lock_interruptible(&s->hw_lock))
		return -ERESTARTSYS;
	ret = pd10_sgx_recover_locked(s, args);
	mutex_unlock(&s->hw_lock);
	return ret;
}

static int pd10_sgx_ioctl_shader_exec(struct drm_device *drm, void *data,
				      struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct pd10_client *c = file->driver_priv;
	struct drm_pd10_sgx_shader_exec *args = data;
	struct drm_gem_object *obj;
	struct pd10_sgx_bo *bo;
	struct drm_pd10_sgx_render3d r;
	dma_addr_t pb_dma;
	u32 *pb, i, bg_colour;
	int slot = -1, ret;
	bool ran = false;
	ktime_t start;

	if (!capable(CAP_SYS_ADMIN))
		return -EACCES;
	if (!c || args->version != PD10_SGX_ABI || args->flags || args->reserved ||
	    args->background > 0xffffffU || args->temps > 16U ||
	    !pd10_sgx_shader_valid(args->shader, args->shader_dwords))
		return -EINVAL;
	if (!s->submit_pt_cpu || !s->submit_pds_cpu || !s->submit_use_cpu)
		return -ENODEV;
	if (args->ctx_id) {
		slot = pd10_sgx_ctx_slot(args->ctx_id);
		if (slot < 0)
			return -EINVAL;
		mutex_lock(&c->lock);
		if (!c->ctx[slot].active) {
			mutex_unlock(&c->lock);
			return -ENOENT;
		}
		mutex_unlock(&c->lock);
	}

	obj = drm_gem_object_lookup(file, args->out_handle);
	if (!obj)
		return -ENOENT;
	bo = container_of(obj, struct pd10_sgx_bo, base);
	if (!bo->mapped || !bo->cpu_addr || bo->size < PD10_SGX_RENDER3D_BYTES) {
		drm_gem_object_put(obj);
		return -EINVAL;
	}
	if (mutex_lock_interruptible(&s->hw_lock)) {
		drm_gem_object_put(obj);
		return -ERESTARTSYS;
	}
	if (s->front == obj || s->quarantine == obj) {
		ret = -EBUSY;
		goto out_unlock;
	}
	pb = dma_alloc_coherent(s->dev, PD10_SGX_PB_BYTES, &pb_dma, GFP_KERNEL);
	if (!pb) {
		ret = -ENOMEM;
		goto out_unlock;
	}
	if (!pd10_sgx_bif_dir_aligned(pb_dma) ||
	    !pd10_sgx_bif_dir_aligned((u64)pb_dma + PD10_SGX_PB_BYTES - 4096U)) {
		ret = -EFAULT;
		goto out_free;
	}

	bg_colour = 0xff000000U | args->background;
	memset(bo->cpu_addr, 0, PD10_SGX_RENDER3D_BYTES);
	memset(pb, 0, PD10_SGX_PB_BYTES);
	memset(s->submit_pds_cpu, 0, 4096U);
	memset(s->submit_use_cpu, 0, 4096U);
	pd10_sgx_stage6_pb(pb, 0xffff0000U);
	pd10_sgx_stage6_pds(s->submit_pds_cpu);
	pd10_sgx_stage6_use(s->submit_use_cpu, (u32)bo->node.start, 0xffff0000U);
	pd10_sgx_stage6_fragment(s->submit_use_cpu + PD10_SGX_USE_BG / 4, bg_colour);
	if (args->temps) {
		u32 groups = (args->temps + 3U) / 4U;

		s->submit_pds_cpu[PD10_SGX_PDS_OBJECT / 4] |= (groups & 0xfU) << 24;
	}
	memcpy(s->submit_use_cpu + PD10_SGX_USE_OBJECT / 4,
	       args->shader, args->shader_dwords * sizeof(u32));

	for (i = 0; i < PD10_SGX_PB_BYTES; i += 4096U)
		s->submit_pt_cpu[pd10_sgx_bif_pt_index(PD10_SGX_PB_VA + i)] =
			pd10_sgx_bif_entry(pb_dma + i);

	memset(&r, 0, sizeof(r));
	r.out_handle = args->out_handle;
	r.scene = PD10_SGX_RENDER3D_RED;
	start = ktime_get();
	ran = true;
	ret = pd10_sgx_run_hw(s, (u32)bo->node.start, NULL, &r, NULL, NULL);
	args->elapsed_us = (u32)ktime_us_delta(ktime_get(), start);
	args->irq_hits = r.irq_hits;
	args->event_status = r.event_status;
	args->bif_int_stat = r.bif_int_stat;
	args->bif_fault = r.bif_fault;

	for (i = 0; i < PD10_SGX_PB_BYTES; i += 4096U)
		s->submit_pt_cpu[pd10_sgx_bif_pt_index(PD10_SGX_PB_VA + i)] = 0;
	dma_wmb();

	s->stats.jobs++;
	s->stats.failures += !!ret;
	s->stats.last_irq = r.irq_hits;

out_free:
	dma_free_coherent(s->dev, PD10_SGX_PB_BYTES, pb, pb_dma);
out_unlock:
	mutex_unlock(&s->hw_lock);
	if (ran && slot >= 0) {
		mutex_lock(&c->lock);
		if (c->ctx[slot].active) {
			c->ctx[slot].submitted_fence++;
			c->ctx[slot].last_bif_stat = args->bif_int_stat;
			c->ctx[slot].last_bif_fault = args->bif_fault;
			if (!ret)
				c->ctx[slot].completed_fence = c->ctx[slot].submitted_fence;
			else
				c->ctx[slot].fault_count++;
			args->fence = c->ctx[slot].completed_fence;
		}
		mutex_unlock(&c->lock);
	}
	dev_info(s->dev,
		 "FAZA2 SHADER_EXEC: ctx=%u dwords=%u temps=%u ret=%d fence=%u irq=%u evt=%08x bif=%08x/%08x us=%u\n",
		 args->ctx_id, args->shader_dwords, args->temps, ret, args->fence,
		 args->irq_hits, args->event_status, args->bif_int_stat,
		 args->bif_fault, args->elapsed_us);
	drm_gem_object_put(obj);
	return ret;
}

static int pd10_sgx_ioctl_bo_mmap(struct drm_device *drm, void *data,
				  struct drm_file *file)
{
	struct drm_pd10_sgx_bo_mmap *args = data;
	struct drm_gem_object *obj;
	int ret;

	(void)drm;
	if (args->version != PD10_SGX_ABI || args->flags || args->reserved)
		return -EINVAL;
	obj = drm_gem_object_lookup(file, args->handle);
	if (!obj)
		return -ENOENT;
	ret = drm_gem_create_mmap_offset(obj);
	if (!ret)
		args->offset = drm_vma_node_offset_addr(&obj->vma_node);
	drm_gem_object_put(obj);
	return ret;
}

static int pd10_sgx_ioctl_bo_wait(struct drm_device *drm, void *data,
				  struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct drm_pd10_sgx_bo_wait *args = data;
	struct drm_gem_object *obj;

	if (args->version != PD10_SGX_ABI || args->flags || args->timeout_ms > 2000U)
		return -EINVAL;
	obj = drm_gem_object_lookup(file, args->handle);
	if (!obj)
		return -ENOENT;
	/* All hardware kicks currently synchronize under hw_lock; acquiring it
	 * guarantees any prior GPU kick touching this BO has finished. */
	if (args->timeout_ms == 0U) {
		if (mutex_trylock(&s->hw_lock)) {
			args->busy = 0U;
			mutex_unlock(&s->hw_lock);
		} else {
			args->busy = 1U;
		}
	} else {
		if (mutex_lock_interruptible(&s->hw_lock)) {
			drm_gem_object_put(obj);
			return -ERESTARTSYS;
		}
		args->busy = 0U;
		mutex_unlock(&s->hw_lock);
	}
	args->reset_count = READ_ONCE(s->reset_count);
	drm_gem_object_put(obj);
	return args->busy ? -EBUSY : 0;
}

static int pd10_sgx_ioctl_bo_info(struct drm_device *drm, void *data,
				  struct drm_file *file)
{
	struct drm_pd10_sgx_bo_info *args = data;
	struct drm_gem_object *obj;
	struct pd10_sgx_bo *bo;

	(void)drm;
	if (args->version != PD10_SGX_ABI || !args->handle)
		return -EINVAL;
	obj = drm_gem_object_lookup(file, args->handle);
	if (!obj)
		return -ENOENT;
	bo = container_of(obj, struct pd10_sgx_bo, base);
	args->gpu_va = bo->mapped ? (u32)bo->node.start : 0U;
	args->dma_addr = (u32)bo->dma_addr;
	args->size = (u32)bo->size;
	args->flags = 0U;
	if (!bo->pages && bo->dma_addr) {
		args->flags |= PD10_BO_INFO_CONTIG;
		if (bo->dma_addr <= 0x20000000U - (1024U * 600U * 2U) &&
		    bo->size >= 1024U * 600U * 2U)
			args->flags |= PD10_BO_INFO_SCANOUT_OK;
	}
	drm_gem_object_put(obj);
	return 0;
}

static int pd10_sgx_submit_host_tiled(struct drm_device *drm,
				      struct drm_pd10_sgx_submit_job *args,
				      struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	struct drm_gem_object *pb_obj = NULL, *rt_obj = NULL;
	struct pd10_sgx_bo *pb_bo, *rt_bo;
	struct pd10_frame_layout layout;
	struct drm_pd10_sgx_render3d r3d;
	u32 rgn_off = args->zls_handle & 0x00ffffffU;
	u32 pixev_rows = (args->zls_handle >> 24) & 0xffU;
	u32 pixev_va = args->use10_va;
	int ret = -EINVAL;

	if (!args->ta_handle || !args->rt_handle ||
	    (args->request_base & 0x000fffffU) || args->request_base >= 0x0f000000U ||
	    !args->pds_va || (args->pds_va & 0xffU) || args->pds_va >= 0x0f000000U ||
	    !args->use0_va || (args->use0_va & 0x7fffU) || args->use0_va >= 0x0f000000U ||
	    pixev_va < args->pds_va || pixev_va >= 0x0f000000U ||
	    !pixev_rows || pixev_rows > 32U ||
	    !pd10_layout(&layout, args->width, args->height))
		return -EINVAL;

	pb_obj = drm_gem_object_lookup(file, args->ta_handle);
	rt_obj = drm_gem_object_lookup(file, args->rt_handle);
	if (!pb_obj || !rt_obj) {
		ret = -ENOENT;
		goto out_put;
	}
	pb_bo = container_of(pb_obj, struct pd10_sgx_bo, base);
	rt_bo = container_of(rt_obj, struct pd10_sgx_bo, base);
	if (!pb_bo->mapped || !rt_bo->mapped ||
	    rt_bo->size < args->width * args->height * 2U ||
	    args->request_base < (u32)pb_bo->node.start ||
	    args->request_base + rgn_off >= (u32)pb_bo->node.start + pb_bo->size) {
		ret = -EINVAL;
		goto out_put;
	}
	if (mutex_lock_interruptible(&s->hw_lock)) {
		ret = -ERESTARTSYS;
		goto out_put;
	}
	if (s->ht_recovery_failed) {
		mutex_unlock(&s->hw_lock);
		ret = -EIO;
		goto out_put;
	}
	memset(&r3d, 0, sizeof(r3d));
	r3d.out_handle = args->rt_handle;
	r3d.scene = PD10_SGX_RENDER3D_RED;
	s->ht_cur.pb_base = args->request_base;
	s->ht_cur.rgn_va = args->request_base + rgn_off;
	s->ht_cur.pds_base = args->pds_va;
	s->ht_cur.use_base = args->use0_va;
	s->ht_cur.pixev_off = pixev_va - args->pds_va;
	s->ht_cur.pixev_rows = pixev_rows;
	s->ht_cur.last_tile = layout.last;
	s->ht_cur.bg_depth = args->clear_argb ? args->clear_argb : 0x3f800000U;
	s->ht_cur.active = true;
	ret = pd10_sgx_run_hw(s, (u32)rt_bo->node.start, NULL, &r3d, &layout, file);
	if ((ret == -EAGAIN || ret == -ETIMEDOUT || ret == -EIO) &&
	    (args->flags & PD10_JOB_FLAG_AUTO_RECOVER) && capable(CAP_SYS_ADMIN)) {
		struct drm_pd10_sgx_recover rec = { .version = PD10_SGX_ABI };
		bool retry = ret == -EAGAIN;
		int recovered = pd10_sgx_recover_locked(s, &rec);

		/* EAGAIN means the job never reached a kick. A render that
		 * timed out may already have modified its target. */
		if (!recovered && retry)
			ret = pd10_sgx_run_hw(s, (u32)rt_bo->node.start, NULL, &r3d, &layout, file);
		if (recovered || (retry && ret)) {
			s->ht_recovery_failed = true;
			dev_warn(s->dev, "SGX host-tiled recovery blocked: reset=%d submit=%d; explicit RECOVER required\n",
				 recovered, ret);
		}
	}
	s->ht_cur.active = false;
	dma_rmb();
	s->stats.jobs++;
	s->stats.failures += !!ret;
	s->stats.last_irq = r3d.irq_hits;
	mutex_unlock(&s->hw_lock);

	args->r3d_irq_hits = r3d.irq_hits;
	args->bif_int_stat = r3d.bif_int_stat;
	args->bif_fault = r3d.bif_fault;
	if (ret)
		dev_warn_ratelimited(drm->dev,
			"submit_job(ht): ret=%d rt=%u %ux%u pb=0x%x rgn=0x%x pds=0x%x use0=0x%x pixev=0x%x rows=%u irq=%u bif=%08x/%08x\n",
			ret, args->rt_handle, args->width, args->height,
			args->request_base, args->request_base + rgn_off,
			args->pds_va, args->use0_va, pixev_va, pixev_rows,
			r3d.irq_hits, r3d.bif_int_stat, r3d.bif_fault);
out_put:
	if (rt_obj)
		drm_gem_object_put(rt_obj);
	if (pb_obj)
		drm_gem_object_put(pb_obj);
	return ret;
}

static int pd10_sgx_ioctl_submit_job(struct drm_device *drm, void *data,
				     struct drm_file *file)
{
	struct pd10_client *c = file->driver_priv;
	struct drm_pd10_sgx_submit_job *args = data;
	u32 valid_flags = PD10_JOB_FLAG_TA | PD10_JOB_FLAG_3D |
			  PD10_JOB_FLAG_ZLS | PD10_JOB_FLAG_AUTO_RECOVER |
			  PD10_JOB_FLAG_HOST_TILED;
	ktime_t t0 = ktime_get();
	int slot = -1, ret = 0;

	if (!c || args->version != PD10_SGX_ABI || (args->flags & ~valid_flags) ||
	    !(args->flags & (PD10_JOB_FLAG_TA | PD10_JOB_FLAG_3D)) ||
	    args->timeout_ms > 2000U)
		return -EINVAL;
	if (args->width < 64U || args->width > 1024U ||
	    args->height < 64U || args->height > 600U ||
	    (args->width & 15U))
		return -EINVAL;
	if (args->ctx_id) {
		slot = pd10_sgx_ctx_slot(args->ctx_id);
		if (slot < 0)
			return -EINVAL;
		mutex_lock(&c->lock);
		if (!c->ctx[slot].active) {
			mutex_unlock(&c->lock);
			return -ENOENT;
		}
		mutex_unlock(&c->lock);
	}

	args->ta_irq_hits = 0U;
	args->r3d_irq_hits = 0U;
	args->bif_int_stat = 0U;
	args->bif_fault = 0U;
	args->fence = 0U;

	if (args->flags & PD10_JOB_FLAG_HOST_TILED) {
		ret = pd10_sgx_submit_host_tiled(drm, args, file);
	} else {
	if (args->flags & PD10_JOB_FLAG_TA) {
		struct drm_pd10_sgx_ta_submit ta;

		memset(&ta, 0, sizeof(ta));
		ta.ta_handle = args->ta_handle;
		ta.request_base = args->request_base;
		ta.pds_va = args->pds_va;
		ta.use0_va = args->use0_va;
		ta.use10_va = args->use10_va;
		if (args->width > 64U || args->height > 64U)
			ta.reserved[0] = (args->width << 16) | args->height;
		ret = pd10_sgx_ioctl_ta_submit(drm, &ta, file);
		if (ret == -EIO)
			dev_info(drm->dev, "ta_submit -EIO: ta=%u req=0x%x pds=0x%x u0=0x%x u10=0x%x\n",
				 ta.ta_handle, ta.request_base, ta.pds_va, ta.use0_va, ta.use10_va);
		dev_info(drm->dev, "submit_job: ta_ret=%d ta=%u %ux%u\n",
			 ret, args->ta_handle, args->width, args->height);
		args->ta_irq_hits = ta.irq_hits;
		args->bif_int_stat = ta.bif_int_stat;
		args->bif_fault = ta.bif_fault;
	}

	if (!ret && (args->flags & PD10_JOB_FLAG_3D)) {
		struct drm_pd10_sgx_render3d r3d;

		memset(&r3d, 0, sizeof(r3d));
		r3d.out_handle = args->rt_handle;
		r3d.scene = PD10_SGX_RENDER3D_RED;
		r3d.event_status = args->clear_argb;
		r3d.reserved[0] = args->ta_handle;
		if (args->width > 64U || args->height > 64U)
			r3d.reserved[1] = (args->width << 16) | args->height;
		ret = pd10_sgx_ioctl_render3d(drm, &r3d, file);
		dev_info(drm->dev, "submit_job: r3d_ret=%d rt=%u %ux%u\n",
			 ret, args->rt_handle, args->width, args->height);
		args->r3d_irq_hits = r3d.irq_hits;
		args->bif_int_stat = r3d.bif_int_stat;
		args->bif_fault = r3d.bif_fault;
	}
	}

	if (ret && !(args->flags & PD10_JOB_FLAG_HOST_TILED) &&
	    (args->flags & PD10_JOB_FLAG_AUTO_RECOVER) && capable(CAP_SYS_ADMIN)) {
		struct drm_pd10_sgx_recover rec;

		memset(&rec, 0, sizeof(rec));
		rec.version = PD10_SGX_ABI;
		(void)pd10_sgx_ioctl_recover(drm, &rec, file);
	}

	args->elapsed_us = (u32)ktime_to_us(ktime_sub(ktime_get(), t0));
	if (slot >= 0) {
		mutex_lock(&c->lock);
		if (c->ctx[slot].active) {
			c->ctx[slot].last_bif_stat = args->bif_int_stat;
			c->ctx[slot].last_bif_fault = args->bif_fault;
			if (!ret) {
				c->ctx[slot].submitted_fence++;
				if (!c->ctx[slot].submitted_fence)
					c->ctx[slot].submitted_fence = 1U;
				c->ctx[slot].completed_fence = c->ctx[slot].submitted_fence;
				args->fence = c->ctx[slot].completed_fence;
			}
		}
		mutex_unlock(&c->lock);
	}
	return ret;
}

#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
static int pd10_kms_get_status(struct drm_device *drm, void *data, struct drm_file *file)
{
	struct pd10_sgx_probe *s = drm->dev_private;
	unsigned long flags;

	spin_lock_irqsave(&drm->event_lock, flags);
	*(struct drm_pd10_sgx_kms_status *)data = s->kms_status;
	spin_unlock_irqrestore(&drm->event_lock, flags);
	return 0;
}
#endif

static const struct drm_ioctl_desc pd10_sgx_ioctls[] = {
	DRM_IOCTL_DEF_DRV(PD10_SGX_GET_PARAM, pd10_sgx_ioctl_get_param, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_BO_CREATE, pd10_sgx_ioctl_bo_create, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_SUBMIT, pd10_sgx_ioctl_submit, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_BO_READ, pd10_sgx_ioctl_bo_read, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_RENDER3D, pd10_sgx_ioctl_render3d, DRM_RENDER_ALLOW),
 DRM_IOCTL_DEF_DRV(PD10_SGX_GET_CAPS, pd10_caps, DRM_RENDER_ALLOW),
 DRM_IOCTL_DEF_DRV(PD10_SGX_BO_WRITE, pd10_upload, DRM_RENDER_ALLOW),
 DRM_IOCTL_DEF_DRV(PD10_SGX_RENDER_BATCH, pd10_batch, DRM_RENDER_ALLOW),
 DRM_IOCTL_DEF_DRV(PD10_SGX_GET_STATS, pd10_stats, DRM_RENDER_ALLOW),
 DRM_IOCTL_DEF_DRV(PD10_SGX_FRAME, pd10_frame, DRM_RENDER_ALLOW),
 DRM_IOCTL_DEF_DRV(PD10_SGX_SUBMIT_BATCH, pd10_enqueue, DRM_RENDER_ALLOW),
 DRM_IOCTL_DEF_DRV(PD10_SGX_WAIT_JOB, pd10_wait_job, DRM_RENDER_ALLOW),
 DRM_IOCTL_DEF_DRV(PD10_SGX_PRESENT, pd10_present_job, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_TA_SUBMIT, pd10_sgx_ioctl_ta_submit, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_CTX_CREATE, pd10_sgx_ioctl_ctx_create, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_CTX_DESTROY, pd10_sgx_ioctl_ctx_destroy, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_WAIT_FENCE, pd10_sgx_ioctl_wait_fence, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_RECOVER, pd10_sgx_ioctl_recover, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_SHADER_EXEC, pd10_sgx_ioctl_shader_exec, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_BO_MMAP, pd10_sgx_ioctl_bo_mmap, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_SUBMIT_JOB, pd10_sgx_ioctl_submit_job, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_BO_WAIT, pd10_sgx_ioctl_bo_wait, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(PD10_SGX_BO_INFO, pd10_sgx_ioctl_bo_info, DRM_RENDER_ALLOW),
#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
	DRM_IOCTL_DEF_DRV(PD10_SGX_KMS_STATUS, pd10_kms_get_status, DRM_MASTER),
#endif
};

DEFINE_DRM_GEM_FOPS(pd10_sgx_drm_fops);

#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
static const u32 pd10_kms_formats[] = {
	DRM_FORMAT_RGB565,
	DRM_FORMAT_XRGB8888,
	DRM_FORMAT_ARGB8888,
};

static const struct drm_display_mode pd10_kms_dpi_mode = {
	DRM_SIMPLE_MODE(1024, 600, 154, 90),
};

static int pd10_kms_conn_get_modes(struct drm_connector *conn)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(conn->dev, &pd10_kms_dpi_mode);
	if (!mode)
		return 0;
	mode->type |= DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	drm_mode_set_name(mode);
	drm_mode_probed_add(conn, mode);
	return 1;
}

static const struct drm_connector_helper_funcs pd10_kms_conn_helper_funcs = {
	.get_modes = pd10_kms_conn_get_modes,
};

static enum drm_connector_status pd10_kms_conn_detect(struct drm_connector *conn,
						      bool force)
{
	(void)conn;
	(void)force;
	return connector_status_connected;
}

static const struct drm_connector_funcs pd10_kms_conn_funcs = {
	.detect = pd10_kms_conn_detect,
	.reset = drm_atomic_helper_connector_reset,
	.fill_modes = drm_helper_probe_single_connector_modes,
	.destroy = drm_connector_cleanup,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

static void pd10_kms_restore_fb0(struct pd10_sgx_probe *s)
{
	typeof(&pd10_dpi_flip) flip = symbol_get(pd10_dpi_flip);
	u32 seq = 0U;

	if (!flip)
		return;
	mutex_lock(&s->hw_lock);
	(void)flip(0U, &seq);
	mutex_unlock(&s->hw_lock);
	symbol_put(pd10_dpi_flip);
}

static void pd10_kms_pipe_enable(struct drm_simple_display_pipe *pipe,
				 struct drm_crtc_state *crtc_state,
				 struct drm_plane_state *plane_state)
{
	(void)pipe;
	(void)crtc_state;
	(void)plane_state;
}

static void pd10_kms_pipe_disable(struct drm_simple_display_pipe *pipe)
{
	struct pd10_sgx_probe *s = pipe->crtc.dev->dev_private;

	if (s)
		pd10_kms_restore_fb0(s);
}

static void pd10_kms_pipe_update(struct drm_simple_display_pipe *pipe,
				 struct drm_plane_state *old_state)
{
	struct drm_crtc *crtc = &pipe->crtc;
	struct drm_plane_state *state = pipe->plane.state;
	struct pd10_sgx_probe *s = crtc->dev->dev_private;
	struct drm_pending_vblank_event *event;
	u32 seq = 0U;
	int rc = -EOPNOTSUPP;

	(void)old_state;
	if (s && state && state->fb) {
		struct drm_gem_object *obj = drm_gem_fb_get_obj(state->fb, 0);

		if (obj) {
			struct pd10_sgx_bo *bo = container_of(obj, struct pd10_sgx_bo, base);
			u32 fmt = state->fb->format ? state->fb->format->format : 0U;

			if (!bo->pages && bo->dma_addr) {
				typeof(&pd10_dpi_flip) flip = symbol_get(pd10_dpi_flip);

				if (flip) {
					if (fmt == DRM_FORMAT_RGB565 &&
					    bo->dma_addr <= 0x20000000U - (1024U * 600U * 2U)) {
						mutex_lock(&s->hw_lock);
						rc = flip((u32)bo->dma_addr, &seq);
						mutex_unlock(&s->hw_lock);
					} else if ((fmt == DRM_FORMAT_XRGB8888 || fmt == DRM_FORMAT_ARGB8888) &&
						   s->kms_xr24_dma[0] && s->kms_xr24_dma[1] &&
						   bo->size >= (size_t)state->fb->pitches[0] * 600U) {
						typeof(&pd10_mdp_blit_phys) mdp = symbol_get(pd10_mdp_blit_phys);

						if (mdp) {
							u8 slot = s->kms_xr24_slot;
							int brc;

							brc = mdp((u32)bo->dma_addr,
								  (u32)s->kms_xr24_dma[slot],
								  PD10_MDP_FMT_XRGB8888,
								  1024U, 600U, state->fb->pitches[0]);
							symbol_put(pd10_mdp_blit_phys);
							if (brc == 0) {
								mutex_lock(&s->hw_lock);
								rc = flip((u32)s->kms_xr24_dma[slot], &seq);
								if (!rc)
									s->kms_xr24_slot ^= 1U;
								mutex_unlock(&s->hw_lock);
							} else {
								rc = brc;
								dev_warn_ratelimited(s->dev,
									"kms xr24 mdp blit failed: rc=%d src=%pad dst=%pad pitch=%u\n",
									brc, &bo->dma_addr, &s->kms_xr24_dma[slot],
									state->fb->pitches[0]);
							}
						}
					}
					symbol_put(pd10_dpi_flip);
				}
			}
		}
	}
	/* Always complete the DRM event. Userspace checks this result before
	 * recycling the previous scanout BO or counting a successful flip. */
	if (s && state && state->fb && rc)
		pd10_kms_restore_fb0(s);
	spin_lock_irq(&crtc->dev->event_lock);
	if (s) {
		s->kms_status.fb_id = state && state->fb ? state->fb->base.id : 0;
		s->kms_status.vsync = seq;
		s->kms_status.error = rc < 0 ? -rc : (rc ? EIO : 0);
	}
	event = crtc->state ? crtc->state->event : NULL;
	if (event) {
		crtc->state->event = NULL;
		drm_crtc_send_vblank_event(crtc, event);
	}
	spin_unlock_irq(&crtc->dev->event_lock);
}

static const struct drm_simple_display_pipe_funcs pd10_kms_pipe_funcs = {
	.enable = pd10_kms_pipe_enable,
	.disable = pd10_kms_pipe_disable,
	.update = pd10_kms_pipe_update,
};

static struct drm_framebuffer *pd10_kms_fb_create(struct drm_device *drm,
						  struct drm_file *file,
						  const struct drm_mode_fb_cmd2 *mode_cmd)
{
	struct pd10_sgx_probe *s = drm->dev_private;

	/* DPI reads tightly packed RGB565. MDP consumes a linear 32-bit source. */
	if (mode_cmd->width != 1024 || mode_cmd->height != 600 ||
	    mode_cmd->offsets[0] || mode_cmd->modifier[0] ||
	    (mode_cmd->pixel_format == DRM_FORMAT_RGB565 ?
	     mode_cmd->pitches[0] != 2048 :
	     (mode_cmd->pitches[0] < 4096 || (mode_cmd->pitches[0] & 3))))
		return ERR_PTR(-EINVAL);

	if (mode_cmd->pixel_format == DRM_FORMAT_XRGB8888 ||
	    mode_cmd->pixel_format == DRM_FORMAT_ARGB8888) {
		typeof(&pd10_mdp_blit_phys) mdp;

		if (!s || !s->kms_xr24_dma[0] || !s->kms_xr24_dma[1]) {
			if (s)
				dev_warn_ratelimited(s->dev, "kms fb_create XR24 rejected: scanout bufs=%u\n",
						     (s->kms_xr24_dma[0] ? 1U : 0U) +
						     (s->kms_xr24_dma[1] ? 1U : 0U));
			return ERR_PTR(-EOPNOTSUPP);
		}
		mdp = symbol_get(pd10_mdp_blit_phys);
		if (!mdp) {
			dev_warn_ratelimited(s->dev, "kms fb_create XR24 rejected: pd10_mdp_blit_phys unavailable\n");
			return ERR_PTR(-EOPNOTSUPP);
		}
		symbol_put(pd10_mdp_blit_phys);
	}
	return drm_gem_fb_create(drm, file, mode_cmd);
}

static const struct drm_mode_config_funcs pd10_kms_mode_funcs = {
	.fb_create = pd10_kms_fb_create,
	.atomic_check = drm_atomic_helper_check,
	.atomic_commit = drm_atomic_helper_commit,
};

static int pd10_kms_dumb_create(struct drm_file *file, struct drm_device *drm,
				struct drm_mode_create_dumb *args)
{
	struct drm_pd10_sgx_bo_create req = {};
	u32 pitch;
	u64 size;
	int ret;

	if (!args->width || !args->height || !args->bpp)
		return -EINVAL;
	pitch = ALIGN(DIV_ROUND_UP(args->width * args->bpp, 8U), 64U);
	size = (u64)pitch * (u64)ALIGN(args->height, 16U);
	if (size == 0ULL || size > PD10_SGX_BO_MAX_SIZE)
		return -EINVAL;
	req.size = (u32)ALIGN(size, 4096U);
	ret = pd10_sgx_ioctl_bo_create(drm, &req, file);
	if (ret)
		return ret;
	args->handle = req.handle;
	args->pitch = pitch;
	args->size = req.size;
	return 0;
}

static void pd10_kms_lastclose(struct drm_device *drm)
{
	struct pd10_sgx_probe *s = drm->dev_private;

	if (s && s->kms_ready)
		pd10_kms_restore_fb0(s);
}
#endif

static const struct drm_driver pd10_sgx_drm_driver = {
	.driver_features = DRIVER_GEM | DRIVER_RENDER
#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
			   | DRIVER_MODESET | DRIVER_ATOMIC
#endif
			   ,
	.open = pd10_client_open,
	.postclose = pd10_client_close,
	.prime_handle_to_fd = drm_gem_prime_handle_to_fd,
	.prime_fd_to_handle = drm_gem_prime_fd_to_handle,
	.gem_prime_import = drm_gem_prime_import,
#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
	.dumb_create = pd10_kms_dumb_create,
	.lastclose = pd10_kms_lastclose,
#endif
	.ioctls = pd10_sgx_ioctls,
	.num_ioctls = ARRAY_SIZE(pd10_sgx_ioctls),
	.fops = &pd10_sgx_drm_fops,
	.name = "pd10-sgx",
	.desc = "MT6575 PowerVR SGX531 DRM KMS+render driver",
	.date = "20261230",
	.major = 0,
	.minor = 2,
	.patchlevel = 0,
};

static void pd10_sgx_drm_teardown(struct pd10_sgx_probe *s)
{
	int i;

	if (s->drm_registered && s->drm) {
#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
		if (s->kms_ready)
			drm_atomic_helper_shutdown(s->drm);
#endif
		drm_dev_unregister(s->drm);
		s->drm_registered = false;
	}
#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
	for (i = 0; i < 2; i++) {
		if (s->kms_xr24_cpu[i]) {
			dma_free_coherent(s->dev, 1024U * 600U * 2U,
					  s->kms_xr24_cpu[i], s->kms_xr24_dma[i]);
			s->kms_xr24_cpu[i] = NULL;
			s->kms_xr24_dma[i] = 0;
		}
	}
#endif
	if (s->drm) {
		drm_dev_put(s->drm);
		s->drm = NULL;
	}
	if (s->mm_ready) {
		drm_mm_takedown(&s->mm);
		s->mm_ready = false;
	}
	for (i = 0; i < 64; i++) {
		if (s->mmu_pt_cpu[i]) {
			dma_free_coherent(s->dev, 4096U, s->mmu_pt_cpu[i], s->mmu_pt_dma[i]);
			s->mmu_pt_cpu[i] = NULL;
			s->mmu_pt_dma[i] = 0;
		}
	}
	if (s->pb_cpu) {
		dma_free_coherent(s->dev, s->pb_size, s->pb_cpu, s->pb_dma);
		s->pb_cpu = NULL;
		s->pb_size = 0;
	}
	if (s->submit_use_cpu) {
		dma_free_coherent(s->dev, 4096U, s->submit_use_cpu, s->submit_use_dma);
		s->submit_use_cpu = NULL;
	}
	if (s->submit_pds_cpu) {
		dma_free_coherent(s->dev, 4096U, s->submit_pds_cpu, s->submit_pds_dma);
		s->submit_pds_cpu = NULL;
	}
	if (s->submit_pt_cpu) {
		dma_free_coherent(s->dev, 4096U, s->submit_pt_cpu, s->submit_pt_dma);
		s->submit_pt_cpu = NULL;
	}
	if (s->mmu_pd_cpu) {
		dma_free_coherent(s->dev, 4096U, s->mmu_pd_cpu, s->mmu_pd_dma);
		s->mmu_pd_cpu = NULL;
		s->mmu_pd_dma = 0;
	}
}

static int pd10_sgx_drm_setup(struct pd10_sgx_probe *s, struct device *dev)
{
	struct drm_device *drm;
	int ret;

	s->dev = dev;
	mutex_init(&s->mmu_lock);
	spin_lock_init(&s->bif_lock);
	s->mmu_pd_cpu = dma_alloc_coherent(dev, 4096U, &s->mmu_pd_dma, GFP_KERNEL);
	if (!s->mmu_pd_cpu || !pd10_sgx_bif_dir_aligned((unsigned long long)s->mmu_pd_dma)) {
		pd10_sgx_drm_teardown(s);
		return -ENOMEM;
	}
	memset(s->mmu_pd_cpu, 0, 4096U);
	s->submit_pt_cpu = dma_alloc_coherent(dev, 4096U, &s->submit_pt_dma, GFP_KERNEL);
	s->submit_pds_cpu = dma_alloc_coherent(dev, 4096U, &s->submit_pds_dma, GFP_KERNEL);
	s->submit_use_cpu = dma_alloc_coherent(dev, 4096U, &s->submit_use_dma, GFP_KERNEL);
	if (!s->submit_pt_cpu || !s->submit_pds_cpu || !s->submit_use_cpu ||
	    !pd10_sgx_bif_dir_aligned((unsigned long long)s->submit_pt_dma) ||
	    !pd10_sgx_bif_dir_aligned((unsigned long long)s->submit_pds_dma) ||
	    !pd10_sgx_bif_dir_aligned((unsigned long long)s->submit_use_dma)) {
		pd10_sgx_drm_teardown(s);
		return -ENOMEM;
	}
	memset(s->submit_pt_cpu, 0, 4096U);
	memset(s->submit_pds_cpu, 0, 4096U);
	memset(s->submit_use_cpu, 0, 4096U);
	s->mmu_pd_cpu[pd10_sgx_bif_pd_index(PD10_SGX_SUBMIT_PDS_VA)] =
		pd10_sgx_bif_entry((unsigned long long)s->submit_pt_dma);
	s->submit_pt_cpu[pd10_sgx_bif_pt_index(PD10_SGX_SUBMIT_PDS_VA)] =
		pd10_sgx_bif_entry((unsigned long long)s->submit_pds_dma);
	s->submit_pt_cpu[pd10_sgx_bif_pt_index(PD10_SGX_SUBMIT_USE_VA)] =
		pd10_sgx_bif_entry((unsigned long long)s->submit_use_dma);
	wmb();
	drm_mm_init(&s->mm, PD10_SGX_VA_START, PD10_SGX_VA_SIZE);
	s->mm_ready = true;

	drm = drm_dev_alloc(&pd10_sgx_drm_driver, dev);
	if (IS_ERR(drm)) {
		ret = PTR_ERR(drm);
		pd10_sgx_drm_teardown(s);
		return ret;
	}
	drm->dev_private = s;
	s->drm = drm;

#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
	ret = drmm_mode_config_init(drm);
	if (ret) {
		pd10_sgx_drm_teardown(s);
		return ret;
	}
	drm->mode_config.min_width = 1024;
	drm->mode_config.max_width = 1024;
	drm->mode_config.min_height = 600;
	drm->mode_config.max_height = 600;
	drm->mode_config.preferred_depth = 16;
	drm->mode_config.funcs = &pd10_kms_mode_funcs;
	for (ret = 0; ret < 2; ret++) {
		s->kms_xr24_cpu[ret] = dma_alloc_coherent(dev, 1024U * 600U * 2U,
							  &s->kms_xr24_dma[ret], GFP_KERNEL);
		if (!s->kms_xr24_cpu[ret] ||
		    s->kms_xr24_dma[ret] > 0x20000000U - (1024U * 600U * 2U)) {
			if (s->kms_xr24_cpu[ret]) {
				dma_free_coherent(dev, 1024U * 600U * 2U,
						  s->kms_xr24_cpu[ret], s->kms_xr24_dma[ret]);
				s->kms_xr24_cpu[ret] = NULL;
				s->kms_xr24_dma[ret] = 0;
			}
		}
	}

	drm_connector_helper_add(&s->kms_conn, &pd10_kms_conn_helper_funcs);
	ret = drm_connector_init(drm, &s->kms_conn, &pd10_kms_conn_funcs,
				 DRM_MODE_CONNECTOR_DPI);
	if (ret) {
		pd10_sgx_drm_teardown(s);
		return ret;
	}
	ret = drm_simple_display_pipe_init(drm, &s->kms_pipe,
					   &pd10_kms_pipe_funcs,
					   pd10_kms_formats,
					   ARRAY_SIZE(pd10_kms_formats),
					   NULL, &s->kms_conn);
	if (ret) {
		pd10_sgx_drm_teardown(s);
		return ret;
	}
	drm_mode_config_reset(drm);
	mutex_lock(&drm->mode_config.mutex);
	drm_helper_probe_single_connector_modes(&s->kms_conn, 1024, 600);
	mutex_unlock(&drm->mode_config.mutex);
	s->kms_ready = true;
#endif

	ret = drm_dev_register(drm, 0);
	if (ret) {
		pd10_sgx_drm_teardown(s);
		return ret;
	}
	s->drm_registered = true;
	s->drm_minor = drm->render ? drm->render->index : -1;
	return 0;
}
#endif

static irqreturn_t pd10_sgx_probe_isr(int irq, void *data)
{
	struct pd10_sgx_probe *s = data;

	if (READ_ONCE(s->irq_expect) && s->sgx_base) {
		u32 ev = readl(s->sgx_base + SGX531_EVENT_STATUS);
		u32 handled = ev & PD10_SGX_EVT_3D_MASK;

#if IS_ENABLED(CONFIG_DRM)
		if (READ_ONCE(s->trace_render) && !s->bif_irq_seen) {
			pd10_sgx_bif_capture(s, "irq", &s->bif_irq);
			s->bif_irq_seen = true;
		}
#endif
		WRITE_ONCE(s->s4f_irq_evt, ev);
		if (handled) {
			u32 clr = (handled == PD10_SGX_EVT_SW_EVENT) ?
				PD10_SGX_EVT_CLEAR_SW : (0x80000000U | handled);

			writel(clr, s->sgx_base + SGX531_EVT_CLEAR);
			writel(0U, s->sgx_base + SGX531_EVT_CLEAR2);
			if (handled & PD10_SGX_EVT_SW_EVENT)
				atomic_inc(&s->irq_sw_hits);
			if (handled & PD10_SGX_EVT_TA_FINISHED)
				atomic_inc(&s->irq_ta_hits);
			if (handled & PD10_SGX_EVT_PBE_END)
				atomic_inc(&s->irq_3d_hits);
			wake_up_all(&s->irq_wq);
			return IRQ_HANDLED;
		}
	}
	atomic_inc(&s->irq_spurious);
	disable_irq_nosync(irq);
	return IRQ_HANDLED;
}

static const char *pd10_sgx_gate_name(enum pd10_sgx_mmio_gate gate)
{
	switch (gate) {
	case PD10_SGX_MMIO_OK:
		return "OK";
	case PD10_SGX_SKIP_NO_MMSYS2:
		return "NO_MMSYS2";
	case PD10_SGX_SKIP_MFG_CTL_OFF:
		return "MFG_CTL_BIT2_OFF";
	case PD10_SGX_SKIP_CORE_CLK_OFF:
		return "MFG_CORE_CK_SEL_ZERO";
	default:
		return "UNKNOWN";
	}
}

static u32 pd10_sgx_xr24_buf_count(const struct pd10_sgx_probe *s)
{
#if IS_ENABLED(CONFIG_DRM_KMS_HELPER)
	return (s->kms_xr24_dma[0] ? 1U : 0U) + (s->kms_xr24_dma[1] ? 1U : 0U);
#else
	(void)s;
	return 0U;
#endif
}

static ssize_t sgx_info_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct pd10_sgx_probe *s = dev_get_drvdata(dev);
	return sysfs_emit(buf,
		"MMIO_READ=%u MMIO_GATE=%s VALID_ID=%u CORE_ID=%08x CORE_REV=%08x\n"
		"CLKGATECTL=%08x CLKGATECTL2=%08x CLKGATESTATUS=%08x SOFT_RESET=%08x\n"
		"BIF_CTRL=%08x BIF_INT_STAT=%08x IRQ=%d\n"
		"MMSYS2_PRESENT=%u MMSYS2_400_BEFORE=%08x MMSYS2_400_AFTER=%08x MMSYS2_400_RESTORED=%08x MMSYS2_504_BEFORE=%08x MMSYS2_504_AFTER=%08x MMSYS2_504_RESTORED=%08x MMSYS2_518=%08x\n"
		"APMIXED_PRESENT=%u APMIXED_706C_BEFORE=%04x APMIXED_706C_AFTER=%04x\n"
		"LARB3_PRESENT=%u LARB3_STAT=%08x LARB3_CON=%08x LARB3_70=%08x LARB3_74=%08x LARB3_MMU=%08x LARB3_G3D_BYPASS=%u\n"
		"GDC_PRESENT=%u GDC_00=%08x GDC_04=%08x GDC_08=%08x GDC_0C=%08x GDC_50=%08x GDC_5C=%08x\n"
		"STAGE2B_RAN=%u LARB3_AFTER=%08x/%08x LARB3_RESTORED=%08x/%08x GDC_AFTER=%08x/%08x/%08x\n"
		"POST_RST_VALID=%u POST_RST_ID=%08x POST_RST_REV=%08x POST_RST_SOFT=%08x POST_RST_BIF=%08x/%08x POST_RST_IDLE=%u/%08x\n"
		"STAGE3A_RAN=%u BIF_PD_OK=%u BIF_DIR=%08x/%08x BIF_CTRL=%08x BIF_INT=%08x BIF_FAULT=%08x BIF_FAULT_ZERO=%u BIF_INVAL_OK=%u BIF_MEM_REQ=%08x EVENT_STAT=%08x IRQ_REG_OK=%u IRQ_RET=%d IRQ_SPURIOUS=%d\n"
		"STAGE3B_RAN=%u BIF_2LVL_OK=%u EVT_STAT2=%08x EVT_EN=%08x EVT_EN_OK=%u PDS_PC=%08x PDS_PC_IDLE=%u BIF_BANK0=%08x USE_BASE0=%08x\n"
		"STAGE4B_DRM=%u DRM_MINOR=%d XR24_BUF=%u\n"
		"STAGE4C_RAN=%u CLKGATE_OK=%u CLKGATE=%08x/%08x/%08x USE15=%08x(%u) PDS_EXEC=%08x(%u) KICKER=%08x(%u) BIF_4C=%08x(%u)\n"
		"STAGE4D_KICK=%u PDS_PC=%08x->%08x BIF_4D=%08x/%08x(%u) EVT_4D=%08x MEMREQ=%08x IDLE_4D=%08x(%u) PROBE_FAULT=%08x/%08x(%u)\n"
		"STAGE4F_USSE=%u IRQ_SW_HITS=%d IRQ_EVT=%08x USE_FAULT=%08x/%08x(%u) PDS_W0=%08x KICK_VAL=%08x D00=%08x CLK_4D=%08x\n"
		"STAGE5A_MEM=%u OUT0=%08x OUT1=%08x OUT_OK=%u\n",
		s->mmio_read, pd10_sgx_gate_name(s->gate), s->valid_id, s->core_id, s->core_rev,
		s->clkgatectl, s->clkgatectl2, s->clkgatestatus, s->soft_reset,
		s->bif_ctrl, s->bif_int_stat, s->irq,
		s->mmsys2_present, s->mmsys2_400_before, s->mmsys2_400_after,
		s->mmsys2_400_restored, s->mmsys2_504_before, s->mmsys2_504_after,
		s->mmsys2_504_restored, s->mmsys2_518,
		s->apmixed_present, s->apmixed_706c_before, s->apmixed_706c_after,
		s->larb3_present, s->larb3_stat, s->larb3_con, s->larb3_70, s->larb3_74,
		s->larb3_mmu_en, s->larb3_m4u_bypass,
		s->gdc_present, s->gdc_00, s->gdc_04, s->gdc_08, s->gdc_0c, s->gdc_50, s->gdc_5c,
		s->stage2b_ran, s->larb3_70_after, s->larb3_74_after,
		s->larb3_70_restored, s->larb3_74_restored,
		s->gdc_08_after, s->gdc_50_after, s->gdc_5c_after,
		s->post_rst_valid, s->post_rst_id, s->post_rst_rev, s->post_rst_soft_reset,
		s->post_rst_bif_ctrl, s->post_rst_bif_int, s->post_rst_idle_ok, s->post_rst_idle,
		s->stage3a_ran, s->s3_pd_ok, s->s3_dir_base_written, s->s3_dir_base_read,
		s->s3_bif_ctrl, s->s3_bif_int, s->s3_bif_fault, s->s3_fault_zero,
		s->s3_inval_ok, s->s3_mem_req, s->s3_event_stat,
		s->s3_irq_reg_ok, s->s3_irq_ret, atomic_read(&s->irq_spurious),
		s->stage3b_ran, s->s3b_bif_2lvl_ok, s->s3b_evt_stat2,
		s->s3b_evt_en_read, s->s3b_evt_en_ok,
		s->s3b_pds_pc_base, s->s3b_pds_pc_idle, s->s3b_bif_bank0, s->s3b_use_base0,
		s->drm_registered, s->drm_minor, pd10_sgx_xr24_buf_count(s),
		s->stage4c_ran, s->s4c_clkgate_ok, s->s4c_clkgate1, s->s4c_clkgate2, s->s4c_clkstat,
		s->s4c_use_base15, s->s4c_use15_ok, s->s4c_pds_exec_base, s->s4c_pds_base_ok,
		s->s4c_event_kicker, s->s4c_kicker_ok, s->s4c_bif_int, s->s4c_bif_clean,
		s->stage4d_ran, s->s4d_pds_pc_before, s->s4d_pds_pc_after,
		s->s4d_bif_int, s->s4d_bif_fault, s->s4d_bif_clean,
		s->s4d_evt_stat, s->s4d_mem_req, s->s4d_idle, s->s4d_idle_ok,
		s->s4d_probe_bif_int, s->s4d_probe_bif_fault, s->s4d_probe_fault_hit,
		s->stage4f_ran, atomic_read(&s->irq_sw_hits), s->s4f_irq_evt,
		s->s4f_use_bif_int, s->s4f_use_bif_fault, s->s4f_use_fault_hit,
		s->s4f_pds_w0, s->s4f_kick_val, s->s4f_d00_after, s->s4f_clkstat_after,
		s->stage5a_ran, s->s5a_out0, s->s5a_out1, s->s5a_out_ok);
}
static DEVICE_ATTR_RO(sgx_info);

static struct attribute *pd10_sgx_attrs[] = {
	&dev_attr_sgx_info.attr,
	NULL,
};
static const struct attribute_group pd10_sgx_group = {
	.attrs = pd10_sgx_attrs,
};

static int pd10_sgx_probe_fn(struct platform_device *pdev)
{
	static const char * const clk_names[PD10_SGX_NCLKS] = {
		"larb3-full", "larb3-half", "g3d", "mfg",
		"mfg-half", "gdc-share", "gdc-half",
	};
	struct device *dev = &pdev->dev;
	struct pd10_sgx_probe *s;
	struct resource *mm2_res, *ap_res, *larb3_res, *gdc_res;
	void __iomem *sgx, *mm2 = NULL, *ap = NULL, *larb3 = NULL, *gdc = NULL;
	u32 clk_sel = 0;
	unsigned int ci;
	int ret;

	if (!of_machine_is_compatible("yecon,pd10"))
		return -ENODEV;

	s = devm_kzalloc(dev, sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;
	mutex_init(&s->hw_lock);
	init_waitqueue_head(&s->irq_wq);
	for (ci = 0; ci < PD10_SGX_NCLKS; ci++)
		s->clks[ci].id = clk_names[ci];

	sgx = devm_platform_ioremap_resource_byname(pdev, "sgx");
	if (IS_ERR(sgx))
		return PTR_ERR(sgx);
	s->sgx = sgx;

	mm2_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "mmsys2");
	if (mm2_res) {
		/* MMSYS2+0x400 overlaps clk-mt6575-pd10's 0xc20c0300..0xc20c0403 region. */
		mm2 = devm_ioremap(dev, mm2_res->start, resource_size(mm2_res));
		if (!mm2)
			return -ENOMEM;
		s->mm2 = mm2;
		s->mmsys2_present = true;
	}

	ap_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "apmixed-mfg");
	if (ap_res) {
		ap = devm_ioremap(dev, ap_res->start, resource_size(ap_res));
		if (!ap)
			return -ENOMEM;
		s->ap = ap;
		s->apmixed_present = true;
	}

	larb3_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-larb3");
	if (larb3_res) {
		/* SMI_LARB3+0x200 is shared read-only with pd10-audio-native. */
		larb3 = devm_ioremap(dev, larb3_res->start, resource_size(larb3_res));
		if (!larb3)
			return -ENOMEM;
		s->larb3 = larb3;
		s->larb3_present = true;
	}

	gdc_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "mfg-gdc");
	if (gdc_res) {
		gdc = devm_ioremap(dev, gdc_res->start, resource_size(gdc_res));
		if (!gdc)
			return -ENOMEM;
		s->gdc = gdc;
		s->gdc_present = true;
	}

	s->irq = platform_get_irq_optional(pdev, 0);
	if (s->irq < 0 && s->irq != -ENXIO)
		dev_warn(dev, "SGX531 IRQ lookup failed: %d\n", s->irq);

	ret = devm_clk_bulk_get(dev, PD10_SGX_NCLKS, s->clks);
	if (ret)
		return ret;

	ret = clk_bulk_prepare_enable(PD10_SGX_NCLKS, s->clks);
	if (ret)
		return ret;

	if (ap) {
		/* Stock PD10 EnableSGXClocks sets bits [11:10] (0x0c00) in 0xc000706c
		 * and preserves them on disable. */
		s->apmixed_706c_before = readw(ap);
		if ((s->apmixed_706c_before & APMIXED_MFG_CK_EN) != APMIXED_MFG_CK_EN)
			writew(s->apmixed_706c_before | APMIXED_MFG_CK_EN, ap);
		s->apmixed_706c_after = readw(ap);
	}

	if (mm2) {
		s->dt_mmsys2_en = of_property_read_bool(dev->of_node, "yecon,sgx-mmsys2-enable");
		s->mmsys2_400_before = readl(mm2 + MMSYS2_MFG_CTL);
		if (s->dt_mmsys2_en &&
		    !(s->mmsys2_400_before & BIT(2))) {
			writel(s->mmsys2_400_before | BIT(2), mm2 + MMSYS2_MFG_CTL);
			s->mmsys2_enabled = true;
		}
		s->mmsys2_400_after = readl(mm2 + MMSYS2_MFG_CTL);
		s->mmsys2_400_restored = s->mmsys2_400_after;
		s->mmsys2_504_before = readl(mm2 + MMSYS2_MFG_CK_SEL);
		if (!of_property_read_u32(dev->of_node, "yecon,sgx-core-clk-sel", &clk_sel) &&
		    pd10_sgx_clk_sel_valid(clk_sel)) {
			s->dt_clk_sel = clk_sel;
			if ((s->mmsys2_504_before & 0x7U) == 0U) {
				writel((s->mmsys2_504_before & ~0x7U) | clk_sel, mm2 + MMSYS2_MFG_CK_SEL);
				s->mmsys2_504_enabled = true;
				udelay(20);
			}
		}
		s->mmsys2_504_after = readl(mm2 + MMSYS2_MFG_CK_SEL);
		s->mmsys2_504_restored = s->mmsys2_504_after;
		s->mmsys2_518 = readl(mm2 + MMSYS2_MFG_IDLE);
	}

	/* Guard against hanging the AXI bus if MFG bridge or core clock mux is off. */
	s->gate = pd10_sgx_mmio_gate(s->mmsys2_present, s->mmsys2_400_after, s->mmsys2_504_after);
	if (s->gate == PD10_SGX_MMIO_OK) {
		/* Read only safe pre-reset registers (see powervr_sgx docs/porting/kernel.md). */
		s->clkgatectl = readl(sgx + SGX531_CLKGATECTL);
		s->clkgatectl2 = readl(sgx + SGX531_CLKGATECTL2);
		s->clkgatestatus = readl(sgx + SGX531_CLKGATESTATUS);
		s->core_id = readl(sgx + SGX531_CORE_ID);
		s->core_rev = readl(sgx + SGX531_CORE_REV);
		s->soft_reset = readl(sgx + SGX531_SOFT_RESET);
		s->bif_ctrl = readl(sgx + SGX531_BIF_CTRL);
		s->bif_int_stat = readl(sgx + SGX531_BIF_INT_STAT);
		s->mmio_read = true;
		s->valid_id = pd10_sgx_id_valid(s->core_id, s->core_rev);
		if (larb3) {
			s->larb3_stat = readl(larb3 + LARB3_STAT);
			s->larb3_con = readl(larb3 + LARB3_CON);
			s->larb3_70 = readl(larb3 + LARB3_OSTD_EN);
			s->larb3_74 = readl(larb3 + LARB3_BWL_EN);
			s->larb3_mmu_en = readl(larb3 + LARB3_MMU_EN);
			s->larb3_m4u_bypass = pd10_sgx_larb3_m4u_bypass(s->larb3_mmu_en);
		}
		if (gdc) {
			s->gdc_00 = readl(gdc + GDC_00);
			s->gdc_04 = readl(gdc + GDC_04);
			s->gdc_08 = readl(gdc + GDC_08);
			s->gdc_0c = readl(gdc + GDC_0C);
			s->gdc_50 = readl(gdc + GDC_50);
			s->gdc_5c = readl(gdc + GDC_5C);
		}
		if (pd10_sgx_stage2b_ready(s->gate, s->valid_id, s->larb3_present,
					   s->gdc_present, s->larb3_mmu_en, s->mmsys2_518)) {
			int poll;

			/* Stock EnableSGXClocks (pvrsrvkm.ko 0x140ec..0x14140) for MT6575 E2. */
			writel(PD10_SGX_LARB3_OSTD_EN, larb3 + LARB3_OSTD_EN);
			writel(PD10_SGX_LARB3_BWL_EN, larb3 + LARB3_BWL_EN);
			s->larb3_70_after = readl(larb3 + LARB3_OSTD_EN);
			s->larb3_74_after = readl(larb3 + LARB3_BWL_EN);

			writel(0xffffffffU, gdc + GDC_08);
			writel(PD10_SGX_GDC_MODE_E2, gdc + GDC_50);
			writel(0U, gdc + GDC_0C);
			writel(1U, gdc + GDC_0C);
			writel(1U, gdc + GDC_04);
			writel(0U, gdc + GDC_04);
			writel(0x00000400U, gdc + GDC_5C);
			s->gdc_08_after = readl(gdc + GDC_08);
			s->gdc_50_after = readl(gdc + GDC_50);
			s->gdc_5c_after = readl(gdc + GDC_5C);

			/* Safe SGX531 SOFT_RESET pulse (no DMA/MMU/IRQ enabled). */
			writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
			udelay(100);
			writel(0U, sgx + SGX531_SOFT_RESET);
			udelay(20);

			s->post_rst_id = readl(sgx + SGX531_CORE_ID);
			s->post_rst_rev = readl(sgx + SGX531_CORE_REV);
			s->post_rst_soft_reset = readl(sgx + SGX531_SOFT_RESET);
			s->post_rst_bif_ctrl = readl(sgx + SGX531_BIF_CTRL);
			s->post_rst_bif_int = readl(sgx + SGX531_BIF_INT_STAT);
			s->post_rst_valid = pd10_sgx_id_valid(s->post_rst_id, s->post_rst_rev);

			/* Stage-3a: BIF MMU page-directory + SGXResetInvalDC + idle IRQ check. */
			if (s->post_rst_valid &&
			    dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32)) == 0) {
				dma_addr_t pd_dma = 0, pt_dma = 0, pg_dma = 0, use_dma = 0, out_dma = 0;
				void *pd_cpu = dma_alloc_coherent(dev, 4096, &pd_dma, GFP_KERNEL);
				void *pt_cpu = NULL, *pg_cpu = NULL, *use_cpu = NULL, *out_cpu = NULL;

				if (pd_cpu && pd10_sgx_bif_dir_aligned((unsigned long long)pd_dma)) {
					memset(pd_cpu, 0, 4096);
					/* Stock SGXReset (pvrsrvkm.ko 0x17dd8..0x17fc4): program 0x0D00 + BIF_DIR_BASE0
					 * under full SOFT_RESET, release BIF (0x3fffe) for InvalDC, then release all. */
					writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
					udelay(100);
					writel(0U, sgx + SGX531_BIF_CTRL);
					writel(0U, sgx + SGX531_BIF_DIR_BASE0);
					writel(PD10_SGX_MNE_SYSCACHE_BYP, sgx + SGX531_MNE_D00);
					writel((u32)pd_dma, sgx + SGX531_BIF_DIR_BASE0);
					udelay(20);
					writel(PD10_SGX_SOFT_RESET_BIF_UP, sgx + SGX531_SOFT_RESET);
					udelay(20);

					/* Stock SGXResetInvalDC (pvrsrvkm.ko 0x17d50..0x17da8) */
					writel(PD10_SGX_BIF_CTRL_INVALDC, sgx + SGX531_BIF_CTRL);
					writel(0U, sgx + SGX531_BIF_CTRL);
					udelay(20);
					for (poll = 0; poll < 100; poll++) {
						s->s3_mem_req = readl(sgx + SGX531_BIF_MEM_REQ);
						if ((s->s3_mem_req & PD10_SGX_BIF_MEM_REQ_MASK) == 0U) {
							s->s3_inval_ok = true;
							break;
						}
						udelay(10);
					}
					writel(0U, sgx + SGX531_SOFT_RESET);
					udelay(20);

					s->s3_dir_base_written = (u32)pd_dma;
					s->s3_dir_base_read = readl(sgx + SGX531_BIF_DIR_BASE0);
					s->s3_pd_ok = (s->s3_dir_base_read == s->s3_dir_base_written);
					s->s3_bif_ctrl = readl(sgx + SGX531_BIF_CTRL);
					s->s3_bif_int = readl(sgx + SGX531_BIF_INT_STAT);
					s->s3_bif_fault = readl(sgx + SGX531_BIF_FAULT);
					s->s3_fault_zero = pd10_sgx_bif_fault_clean(s->s3_bif_int);
					s->s3_event_stat = readl(sgx + SGX531_EVENT_STATUS);

					/* Stage-3b: 2-level BIF MMU (PD -> PT -> page) + event/PDS register contract. */
					/* Verify IRQ 31 (SPI 88, LEVEL_LOW) stays silent while idle and armed. */
					if (s->irq > 0) {
						s->s3_irq_ret = request_irq(s->irq, pd10_sgx_probe_isr,
									    0, "pd10-sgx-probe", s);
						if (s->s3_irq_ret == 0)
							s->s3_irq_reg_ok = true;
					}

					if (s->s3_pd_ok && s->s3_inval_ok && s->s3_fault_zero) {
						pt_cpu = dma_alloc_coherent(dev, 4096, &pt_dma, GFP_KERNEL);
						pg_cpu = dma_alloc_coherent(dev, 4096, &pg_dma, GFP_KERNEL);
						use_cpu = dma_alloc_coherent(dev, 4096, &use_dma, GFP_KERNEL);
						out_cpu = dma_alloc_coherent(dev, 4096, &out_dma, GFP_KERNEL);
						if (pt_cpu && pg_cpu && use_cpu && out_cpu &&
						    pd10_sgx_bif_dir_aligned((unsigned long long)pt_dma) &&
						    pd10_sgx_bif_dir_aligned((unsigned long long)pg_dma) &&
						    pd10_sgx_bif_dir_aligned((unsigned long long)use_dma) &&
						    pd10_sgx_bif_dir_aligned((unsigned long long)out_dma)) {
							u32 *pd_tbl = pd_cpu;
							u32 *pt_tbl = pt_cpu;
							u32 *out_words = out_cpu;
							u32 pde = pd10_sgx_bif_entry((unsigned long long)pt_dma);
							u32 pte = pd10_sgx_bif_entry((unsigned long long)pg_dma);
							u32 use_pte = pd10_sgx_bif_entry((unsigned long long)use_dma);
							u32 out_pte = pd10_sgx_bif_entry((unsigned long long)out_dma);
							u32 ev1, ev2, bif_int2;
							bool inval2_ok = false;

							memset(pt_cpu, 0, 4096);
							memset(pg_cpu, 0, 4096);
							memset(use_cpu, 0, 4096);
							memset(out_cpu, 0, 4096);
							out_words[0] = PD10_SGX_OUT_SENTINEL;
							out_words[1] = PD10_SGX_OUT_SENTINEL;
							pd_tbl[pd10_sgx_bif_pd_index(PD10_SGX_BIF_TEST_VA)] = pde;
							pt_tbl[pd10_sgx_bif_pt_index(PD10_SGX_BIF_TEST_VA)] = pte;
							pt_tbl[pd10_sgx_bif_pt_index(PD10_SGX_USE_TEST_VA)] = use_pte;
							pt_tbl[pd10_sgx_bif_pt_index(PD10_SGX_OUT_TEST_VA)] = out_pte;
							wmb();

							writel(PD10_SGX_BIF_CTRL_INVALDC, sgx + SGX531_BIF_CTRL);
							writel(0U, sgx + SGX531_BIF_CTRL);
							udelay(20);
							for (poll = 0; poll < 100; poll++) {
								if ((readl(sgx + SGX531_BIF_MEM_REQ) &
								     PD10_SGX_BIF_MEM_REQ_MASK) == 0U) {
									inval2_ok = true;
									break;
								}
								udelay(10);
							}
							bif_int2 = readl(sgx + SGX531_BIF_INT_STAT);
							s->s3b_bif_2lvl_ok = inval2_ok &&
									     pd10_sgx_bif_fault_clean(bif_int2) &&
									     (pd_tbl[pd10_sgx_bif_pd_index(PD10_SGX_BIF_TEST_VA)] == pde) &&
									     (pt_tbl[pd10_sgx_bif_pt_index(PD10_SGX_BIF_TEST_VA)] == pte);

							/* Clear both event banks as in stock SGXReset (0x17eec..0x17f18). */
							ev1 = readl(sgx + SGX531_EVENT_STATUS);
							writel(ev1, sgx + SGX531_EVT_CLEAR);
							ev2 = readl(sgx + SGX531_EVENT_STATUS2);
							writel(ev2, sgx + SGX531_EVT_CLEAR2);
							s->s3b_evt_stat2 = readl(sgx + SGX531_EVENT_STATUS2);

							/* Verify EVENT_HOST_ENABLE (SW_EVENT) readback and RO PDS_PC_BASE idle. */
							writel(PD10_SGX_EVT_SW_EVENT, sgx + SGX531_EVT_ENABLE);
							s->s3b_evt_en_read = readl(sgx + SGX531_EVT_ENABLE);
							s->s3b_evt_en_ok = (s->s3b_evt_en_read == PD10_SGX_EVT_SW_EVENT);
							s->s3b_pds_pc_base = readl(sgx + SGX531_PDS_PC_BASE);
							s->s3b_pds_pc_idle = (s->s3b_pds_pc_base == 0U);
							/* Skip USE/BIF-bank reads while CLKGATECTL=0 (gated USE stalls AXI). */
							usleep_range(1000, 1500);
							writel(0U, sgx + SGX531_EVT_ENABLE);
							s->stage3b_ran = true;

							/* Stage-4c: un-gate SGX531 sub-blocks (libsrv_init.so 0x1778..0x1b00)
							 * and verify Event-DM USE/PDS base register contract (no kick yet). */
							if (s->s3b_bif_2lvl_ok && s->s3b_evt_en_ok) {
								u32 use15_want = pd10_sgx_use_code_base(PD10_SGX_USE_TEST_VA,
													PD10_SGX_USE_DM_EVENT);

								writel(PD10_SGX_CLKGATECTL_RUN, sgx + SGX531_CLKGATECTL);
								writel(PD10_SGX_CLKGATECTL2_RUN, sgx + SGX531_CLKGATECTL2);
								udelay(20);
								s->s4c_clkgate1 = readl(sgx + SGX531_CLKGATECTL);
								s->s4c_clkgate2 = readl(sgx + SGX531_CLKGATECTL2);
								s->s4c_clkstat = readl(sgx + SGX531_CLKGATESTATUS);
								s->s4c_clkgate_ok = (s->s4c_clkgate1 == PD10_SGX_CLKGATECTL_RUN &&
										     s->s4c_clkgate2 == PD10_SGX_CLKGATECTL2_RUN &&
										     s->s4c_clkstat != 0U);

								if (s->s4c_clkgate_ok) {
									u32 *pds_code = pg_cpu;
									u32 *use_code = use_cpu;
									int k;

									/* Stage-5a: 24-byte PDS DOUTU+HALT launching USSE shader that stores
									 * PD10_SGX_OUT_MAGIC0/1 to GPU VA 0x00402000 (BIF PT[2] -> coherent RAM),
									 * flushes via IDF+WDF drc0, triggers SW_EVENT (IRQ #31), and ends cleanly. */
									pds_code[0] = PD10_SGX_PDS_DOUTU0_EVT;
									pds_code[1] = PD10_SGX_PDS_DOUTU1_EVT;
									pds_code[2] = PD10_SGX_PDS_DOUTU2_EVT;
									pds_code[3] = 0U;
									pds_code[4] = PD10_SGX_PDS_INST_DOUTU;
									pds_code[5] = PD10_SGX_PDS_INST_HALT;
									use_code[0]  = pd10_sgx_use_limm_lo(1U, PD10_SGX_OUT_TEST_VA);
									use_code[1]  = pd10_sgx_use_limm_hi(PD10_SGX_OUT_TEST_VA);
									use_code[2]  = pd10_sgx_use_limm_lo(2U, PD10_SGX_OUT_MAGIC0);
									use_code[3]  = pd10_sgx_use_limm_hi(PD10_SGX_OUT_MAGIC0);
									use_code[4]  = pd10_sgx_use_st_lo(1U, 0U, 2U);
									use_code[5]  = PD10_SGX_USE_ST_HI;
									use_code[6]  = pd10_sgx_use_limm_lo(2U, PD10_SGX_OUT_MAGIC1);
									use_code[7]  = pd10_sgx_use_limm_hi(PD10_SGX_OUT_MAGIC1);
									use_code[8]  = pd10_sgx_use_st_lo(1U, 1U, 2U);
									use_code[9]  = PD10_SGX_USE_ST_HI;
									use_code[10] = PD10_SGX_USE_IDF_LO;
									use_code[11] = PD10_SGX_USE_IDF_HI;
									use_code[12] = PD10_SGX_USE_WDF_LO;
									use_code[13] = PD10_SGX_USE_WDF_HI;
									use_code[14] = PD10_SGX_USE_LIMM_SW_LO;
									use_code[15] = PD10_SGX_USE_LIMM_SW_HI;
									use_code[16] = PD10_SGX_USE_STR_EVT_LO;
									use_code[17] = PD10_SGX_USE_STR_EVT_HI;
									for (k = 9; k < 16; k++) {
										use_code[k * 2] = PD10_SGX_USE_NOP_END_LO;
										use_code[k * 2 + 1] = PD10_SGX_USE_NOP_END_HI;
									}
									wmb();
									writel(PD10_SGX_BIF_CTRL_INVALDC, sgx + SGX531_BIF_CTRL);
									writel(0U, sgx + SGX531_BIF_CTRL);
									udelay(20);

									s->s3b_bif_bank0 = readl(sgx + SGX531_MNE_D00);
									s->s3b_use_base0 = readl(sgx + SGX531_USE_CODE_BASE0);
									/* Re-apply MT6575 SysCacheBypass (0x0D00) with clocks running and follow
									 * exact stock InitPart2 order (libsrv_init.so 0x16d8, 0x1884..0x1a1c). */
									writel(PD10_SGX_MNE_SYSCACHE_BYP, sgx + SGX531_MNE_D00);
									s->s4f_d00_after = readl(sgx + SGX531_MNE_D00);
									writel(0U, sgx + SGX531_EVENT_TIMER);
									writel(0U, sgx + SGX531_EVT_ENABLE2);
									writel(0U, sgx + SGX531_EVT_TIMER);
									writel(0U, sgx + SGX531_DMS_G2);
									writel(0U, sgx + SGX531_DMS_G3);
									writel(PD10_SGX_DMS_G1, sgx + SGX531_DMS_G1);
									writel(PD10_SGX_MNE_CTRL, sgx + SGX531_MNE_CTRL);
									writel(0U, sgx + SGX531_DMS_G4);
									writel(0x00000040U, sgx + SGX531_PDS_KICK_SZ);
									writel(0x0000ffffU, sgx + SGX531_EDM_MASK);
									writel(0x0007c000U, sgx + SGX531_USE_G0);
									for (k = 0; k < 15; k++)
										writel(0U, sgx + SGX531_USE_CODE_BASE0 + (k * 4));
									writel(use15_want, sgx + SGX531_USE_CODE_BASE15);
									writel(PD10_SGX_PDS_TEST_VA, sgx + SGX531_PDS_EXEC_BASE);
									writel(PD10_SGX_PDS_INV_CSC, sgx + SGX531_PDS_INV);
									writel(PD10_SGX_EVENT_KICKER_VA, sgx + SGX531_EVENT_KICKER);
									s->s4c_use_base15 = readl(sgx + SGX531_USE_CODE_BASE15);
									s->s4c_pds_exec_base = readl(sgx + SGX531_PDS_EXEC_BASE);
									s->s4c_event_kicker = readl(sgx + SGX531_EVENT_KICKER);
									s->s4c_use15_ok = (s->s4c_use_base15 == use15_want);
									s->s4c_pds_base_ok = (s->s4c_pds_exec_base == PD10_SGX_PDS_TEST_VA);
									s->s4c_kicker_ok = (s->s4c_event_kicker == PD10_SGX_EVENT_KICKER_VA);
									s->s4c_bif_int = readl(sgx + SGX531_BIF_INT_STAT);
									s->s4c_bif_clean = pd10_sgx_bif_fault_clean(s->s4c_bif_int);

									if (s->s4c_pds_base_ok && s->s4c_kicker_ok && s->s4c_bif_clean) {
										writel(0U, sgx + SGX531_EDM_ADDR);
										writel(1U, sgx + SGX531_EDM_DSIZE);
										writel(PD10_SGX_EDM_CTRL, sgx + SGX531_EDM_CTRL);
										writel(PD10_SGX_DMS_CTRL, sgx + SGX531_DMS_CTRL);
										writel(PD10_SGX_CLKGATECTL_AUTO, sgx + SGX531_CLKGATECTL);
										writel(PD10_SGX_CLKGATECTL2_AUTO, sgx + SGX531_CLKGATECTL2);
										udelay(20);

										s->sgx_base = sgx;
										writel(0xffffffffU, sgx + SGX531_EVT_CLEAR);
										writel(0U, sgx + SGX531_EVT_CLEAR2);
										smp_wmb();
										WRITE_ONCE(s->irq_expect, true);
										writel(PD10_SGX_EVT_SW_EVENT, sgx + SGX531_EVT_ENABLE);
										s->s4d_pds_pc_before = readl(sgx + SGX531_PDS_PC_BASE);
										writel(1U, sgx + SGX531_EVENT_KICK2);
										udelay(50);
										for (poll = 0; poll < 200; poll++) {
											s->s4d_idle = readl(mm2 + MMSYS2_MFG_IDLE);
											if (s->s4d_idle & 1U)
												s->s4d_idle_ok = true;
											if (atomic_read(&s->irq_sw_hits) > 0 && s->s4d_idle_ok)
												break;
											udelay(10);
										}
										s->s4d_pds_pc_after = readl(sgx + SGX531_PDS_PC_BASE);
										s->s4d_bif_int = readl(sgx + SGX531_BIF_INT_STAT);
										s->s4d_bif_fault = readl(sgx + SGX531_BIF_FAULT);
										s->s4d_bif_clean = pd10_sgx_bif_fault_clean(s->s4d_bif_int);
										s->s4d_evt_stat = readl(sgx + SGX531_EVENT_STATUS);
										s->s4d_mem_req = readl(sgx + SGX531_BIF_MEM_REQ);
										s->s4f_clkstat_after = readl(sgx + SGX531_CLKGATESTATUS);
										rmb();
										s->s4f_pds_w0 = pds_code[0];
										s->s4f_kick_val = pds_code[(PD10_SGX_EVENT_KICKER_VA - PD10_SGX_PDS_TEST_VA) / 4U];
										s->s5a_out0 = out_words[0];
										s->s5a_out1 = out_words[1];
										s->s5a_out_ok = (s->s5a_out0 == PD10_SGX_OUT_MAGIC0 &&
												 s->s5a_out1 == PD10_SGX_OUT_MAGIC1);
										s->stage5a_ran = true;
										writel(0U, sgx + SGX531_EVT_ENABLE);
										writel(0xffffffffU, sgx + SGX531_EVT_CLEAR);
										(void)readl(sgx + SGX531_EVT_ENABLE);
										WRITE_ONCE(s->irq_expect, false);
										s->stage4f_ran = true;

										/* Kick 2A: unmap PT[1] (VA=0x00401000) to prove DOUTU dispatches USSE fetch. */
										pt_tbl[pd10_sgx_bif_pt_index(PD10_SGX_USE_TEST_VA)] = 0U;
										wmb();
										writel(PD10_SGX_BIF_CTRL_INVALDC, sgx + SGX531_BIF_CTRL);
										writel(0U, sgx + SGX531_BIF_CTRL);
										writel(PD10_SGX_PDS_INV_CSC, sgx + SGX531_PDS_INV);
										udelay(20);
										writel(1U, sgx + SGX531_EVENT_KICK2);
										udelay(200);
										s->s4f_use_bif_int = readl(sgx + SGX531_BIF_INT_STAT);
										s->s4f_use_bif_fault = readl(sgx + SGX531_BIF_FAULT);
										s->s4f_use_fault_hit =
											(!pd10_sgx_bif_fault_clean(s->s4f_use_bif_int) &&
											 s->s4f_use_bif_fault == PD10_SGX_USE_TEST_VA);

										/* Kick 2B: shift ONLY EDM_ADDR to unmapped PD[2] (0x00800000) while keeping
										 * EVENT_KICKER mapped to prove which register drives EVENT_KICK fetch. */
										writel(PD10_SGX_EDM_UNMAPPED_OFF, sgx + SGX531_EDM_ADDR);
										writel(PD10_SGX_PDS_INV_CSC, sgx + SGX531_PDS_INV);
										writel(1U, sgx + SGX531_EVENT_KICK2);
										udelay(200);
										s->s4d_probe_bif_int = readl(sgx + SGX531_BIF_INT_STAT);
										s->s4d_probe_bif_fault = readl(sgx + SGX531_BIF_FAULT);
										s->s4d_probe_fault_hit =
											(!pd10_sgx_bif_fault_clean(s->s4d_probe_bif_int) &&
											 s->s4d_probe_bif_fault == PD10_SGX_PDS_UNMAPPED_VA);

										/* Stock SGXDeinitialise order (libsrv_init.so 0x1a74..0x1ab8). */
										writel(0U, sgx + SGX531_DMS_CTRL);
										writel(0U, sgx + SGX531_EDM_ADDR);
										writel(0U, sgx + SGX531_EDM_DSIZE);
										writel(0U, sgx + SGX531_EDM_CTRL);
										s->stage4d_ran = true;
									}

									/* Stock deinit order (libsrv_init.so 0x1ab8..0x1b00). */
									writel(0U, sgx + SGX531_EVENT_KICKER);
									writel(0U, sgx + SGX531_PDS_EXEC_BASE);
									writel(0U, sgx + SGX531_USE_CODE_BASE15);
								}
								writel(0U, sgx + SGX531_CLKGATECTL);
								writel(0U, sgx + SGX531_CLKGATECTL2);
								udelay(20);
								s->stage4c_ran = true;
							}
						}
					}

					if (s->s3_irq_reg_ok) {
						usleep_range(1000, 1500);
						free_irq(s->irq, s);
					}
					s->sgx_base = NULL;

					/* Cleanly clear BIF page directory before freeing DMA pages. */
					writel(PD10_SGX_SOFT_RESET_ALL, sgx + SGX531_SOFT_RESET);
					udelay(50);
					writel(0U, sgx + SGX531_BIF_DIR_BASE0);
					writel(0U, sgx + SGX531_SOFT_RESET);
					udelay(20);
					if (out_cpu)
						dma_free_coherent(dev, 4096, out_cpu, out_dma);
					if (use_cpu)
						dma_free_coherent(dev, 4096, use_cpu, use_dma);
					if (pg_cpu)
						dma_free_coherent(dev, 4096, pg_cpu, pg_dma);
					if (pt_cpu)
						dma_free_coherent(dev, 4096, pt_cpu, pt_dma);
					s->stage3a_ran = true;
				}
				if (pd_cpu)
					dma_free_coherent(dev, 4096, pd_cpu, pd_dma);
			}

			/* Stock DisableSGXClocks idle check + GDC flush (0x13fbc..0x13fec). */
			for (poll = 0; poll < 100; poll++) {
				s->post_rst_idle = readl(mm2 + MMSYS2_MFG_IDLE);
				if (s->post_rst_idle & 1U) {
					s->post_rst_idle_ok = true;
					break;
				}
				udelay(10);
			}
			writel(0x000000ffU, gdc + GDC_08);
			writel(1U, gdc + GDC_04);
			writel(0U, gdc + GDC_04);

			/* Restore GDC and shared LARB3 registers so G2D/audio stay untouched. */
			writel(s->gdc_50, gdc + GDC_50);
			writel(s->gdc_5c, gdc + GDC_5C);
			writel(s->larb3_70, larb3 + LARB3_OSTD_EN);
			writel(s->larb3_74, larb3 + LARB3_BWL_EN);
			s->larb3_70_restored = readl(larb3 + LARB3_OSTD_EN);
			s->larb3_74_restored = readl(larb3 + LARB3_BWL_EN);
			s->stage2b_ran = true;
		}
	} else {
		dev_warn(dev, "SGX531 MMIO skipped (%s): MM2_400=%08x MM2_504=%08x MM2_518=%08x\n",
			 pd10_sgx_gate_name(s->gate), s->mmsys2_400_after,
			 s->mmsys2_504_after, s->mmsys2_518);
	}

	/* Restore MMSYS2+0x504 and +0x400 if we enabled them (with readback).
	 * Note: clk-mt6575-pd10 preserves shared MM2 clock gates in pd10_unprepare();
	 * clk_bulk_disable_unprepare() releases our CCF consumer reference only. */
	if (mm2 && s->mmsys2_504_enabled) {
		writel(s->mmsys2_504_before, mm2 + MMSYS2_MFG_CK_SEL);
		s->mmsys2_504_restored = readl(mm2 + MMSYS2_MFG_CK_SEL);
	}
	if (mm2 && s->mmsys2_enabled) {
		writel(s->mmsys2_400_before, mm2 + MMSYS2_MFG_CTL);
		s->mmsys2_400_restored = readl(mm2 + MMSYS2_MFG_CTL);
	}

	clk_bulk_disable_unprepare(PD10_SGX_NCLKS, s->clks);

	s->drm_minor = -1;
#if IS_ENABLED(CONFIG_DRM)
	if (s->stage3b_ran && s->s3b_bif_2lvl_ok) {
		ret = pd10_sgx_drm_setup(s, dev);
		if (ret)
			dev_warn(dev, "SGX531 DRM render node setup failed: %d\n", ret);
	}
#endif

	dev_info(dev,
		 "SGX531 probe: read=%u gate=%s valid=%u ID=%08x REV=%08x CLK=%08x/%08x STA=%08x RST=%08x BIF=%08x/%08x IRQ=%d MM2=%08x->%08x->%08x CK504=%08x->%08x->%08x AP706C=%04x->%04x IDLE518=%08x LARB3=%08x/%08x/%08x GDC=%08x/%08x/%08x S2B=%u RST_OK=%u RST_BIF=%08x/%08x RST_IDLE=%u S3A=%u PD=%u INV=%u FLT0=%u IRQ_OK=%u SPUR=%d S3B=%u L2=%u EV=%u PDS=%u S4C=%u CG=%u U15=%u PB=%u KK=%u S4D=%u B4D=%u ID4=%u PF=%08x(%u) S4F=%u SW=%d/%08x UF=%08x(%u) S5A=%u OUT=%08x/%08x(%u) DRM=%u/%d XR24_BUF=%u\n",
		 s->mmio_read, pd10_sgx_gate_name(s->gate), s->valid_id,
		 s->core_id, s->core_rev,
		 s->clkgatectl, s->clkgatectl2, s->clkgatestatus, s->soft_reset,
		 s->bif_ctrl, s->bif_int_stat, s->irq,
		 s->mmsys2_400_before, s->mmsys2_400_after, s->mmsys2_400_restored,
		 s->mmsys2_504_before, s->mmsys2_504_after, s->mmsys2_504_restored,
		 s->apmixed_706c_before, s->apmixed_706c_after, s->mmsys2_518,
		 s->larb3_70, s->larb3_74, s->larb3_mmu_en,
		 s->gdc_08, s->gdc_50, s->gdc_5c,
		 s->stage2b_ran, s->post_rst_valid,
		 s->post_rst_bif_ctrl, s->post_rst_bif_int, s->post_rst_idle_ok,
		 s->stage3a_ran, s->s3_pd_ok, s->s3_inval_ok, s->s3_fault_zero,
		 s->s3_irq_reg_ok, atomic_read(&s->irq_spurious),
		 s->stage3b_ran, s->s3b_bif_2lvl_ok, s->s3b_evt_en_ok, s->s3b_pds_pc_idle,
		 s->stage4c_ran, s->s4c_clkgate_ok, s->s4c_use15_ok, s->s4c_pds_base_ok, s->s4c_kicker_ok,
		 s->stage4d_ran, s->s4d_bif_clean, s->s4d_idle_ok,
		 s->s4d_probe_bif_fault, s->s4d_probe_fault_hit,
		 s->stage4f_ran, atomic_read(&s->irq_sw_hits), s->s4f_irq_evt,
		 s->s4f_use_bif_fault, s->s4f_use_fault_hit,
		 s->stage5a_ran, s->s5a_out0, s->s5a_out1, s->s5a_out_ok,
		 s->drm_registered, s->drm_minor, pd10_sgx_xr24_buf_count(s));

	platform_set_drvdata(pdev, s);
	ret = devm_device_add_group(dev, &pd10_sgx_group);
	if (ret)
		dev_warn(dev, "SGX531 probe sysfs unavailable: %d\n", ret);

	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 11, 0)
static void pd10_sgx_probe_remove(struct platform_device *pdev)
{
#if IS_ENABLED(CONFIG_DRM)
	struct pd10_sgx_probe *s = platform_get_drvdata(pdev);

	if (s)
		pd10_sgx_drm_teardown(s);
#endif
}
#else
static int pd10_sgx_probe_remove(struct platform_device *pdev)
{
#if IS_ENABLED(CONFIG_DRM)
	struct pd10_sgx_probe *s = platform_get_drvdata(pdev);

	if (s)
		pd10_sgx_drm_teardown(s);
#endif
	return 0;
}
#endif

static const struct of_device_id pd10_sgx_probe_ids[] = {
	{ .compatible = "yecon,pd10-sgx-probe" },
	{ }
};
MODULE_DEVICE_TABLE(of, pd10_sgx_probe_ids);

static struct platform_driver pd10_sgx_probe_drv = {
	.probe = pd10_sgx_probe_fn,
	.remove = pd10_sgx_probe_remove,
	.driver = {
		.name = "pd10-sgx-probe",
		.of_match_table = pd10_sgx_probe_ids,
	},
};
module_platform_driver(pd10_sgx_probe_drv);
MODULE_LICENSE("GPL");
