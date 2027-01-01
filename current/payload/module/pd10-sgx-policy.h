/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_SGX_POLICY_H
#define PD10_SGX_POLICY_H
#ifdef __KERNEL__
#include <linux/errno.h>
#else
#include <errno.h>
#endif
/* MT6575 SGX531 Stage-1 pre-reset probe safety guards.
 *
 * Ref: Demeterp/w732_kernel_src sysutils_linux.c (EnableSGXClocks):
 * - MMSYS2_CONFG + 0x400 bit 2 enables the MFG bridge gate.
 * - MMSYS2_CONFG + 0x504 bits [2:0] select MFG_CORE_CK_SEL (0x4 or 0x6 in BSP).
 * Ref: The1TrueJoe/powervr_sgx docs/porting/kernel.md:
 * - Reading SGX registers while the core clock is gated can hang the bus.
 *
 * Refuse SGX MMIO reads unless MMSYS2 is mapped, bit 2 of +0x400 is set,
 * and a nonzero core clock mux is present in +0x504[2:0].
 */
enum pd10_sgx_mmio_gate {
	PD10_SGX_MMIO_OK = 0,
	PD10_SGX_SKIP_NO_MMSYS2 = 1,
	PD10_SGX_SKIP_MFG_CTL_OFF = 2,
	PD10_SGX_SKIP_CORE_CLK_OFF = 3,
};

static inline enum pd10_sgx_mmio_gate pd10_sgx_mmio_gate(
	unsigned int mmsys2_present, unsigned int mmsys2_400,
	unsigned int mmsys2_504)
{
	if (!mmsys2_present)
		return PD10_SGX_SKIP_NO_MMSYS2;
	if (!(mmsys2_400 & (1U << 2)))
		return PD10_SGX_SKIP_MFG_CTL_OFF;
	if ((mmsys2_504 & 0x7U) == 0U)
		return PD10_SGX_SKIP_CORE_CLK_OFF;
	return PD10_SGX_MMIO_OK;
}

static inline int pd10_sgx_id_valid(unsigned int core_id, unsigned int core_rev)
{
	return core_id != 0U && core_id != 0xffffffffU && core_rev != 0xffffffffU;
}

static inline int pd10_sgx_clk_sel_valid(unsigned int sel)
{
	return sel == 0x4U || sel == 0x6U;
}

/* MT6575 SMI_LARB3+0x200 (SMI_LARB_MMU_EN): bit 0 translates G3D/MFG port 0. */
static inline int pd10_sgx_larb3_m4u_bypass(unsigned int mmu_en)
{
	return (mmu_en & 0x1U) == 0U;
}

#define PD10_SGX_SOFT_RESET_ALL    0x0003ffffU
#define PD10_SGX_SOFT_RESET_BIF_UP 0x0003fffeU /* pvrsrvkm.ko 0x17cd4: release BIF first */
#define PD10_SGX_MNE_SYSCACHE_BYP  0x00008180U /* pvrsrvkm.ko 0x17e0c + SysCacheBypass 0x13f50 */
#define PD10_SGX_GDC_MODE_E2    1U
#define PD10_SGX_LARB3_OSTD_EN  0x01010101U
#define PD10_SGX_LARB3_BWL_EN   0x00000001U

/* Stage-2b guard: only program LARB3+0x70/74, MFG_GDC and SGX531 SOFT_RESET
 * when MMIO is gated OK, CORE_ID/REV are valid, LARB3/GDC are mapped,
 * G3D M4U is bypassed, and MFG reports idle (MMSYS2+0x518 bit 0). */
static inline int pd10_sgx_stage2b_ready(
	enum pd10_sgx_mmio_gate gate, unsigned int valid_id,
	unsigned int larb3_present, unsigned int gdc_present,
	unsigned int larb3_mmu_en, unsigned int mmsys2_518)
{
	return gate == PD10_SGX_MMIO_OK && valid_id && larb3_present &&
	       gdc_present && pd10_sgx_larb3_m4u_bypass(larb3_mmu_en) &&
	       (mmsys2_518 & 0x1U) != 0U;
}

#define PD10_SGX_BIF_CTRL_INVALDC  0x00000008U
#define PD10_SGX_BIF_FAULT_MASK    0x00003fffU
#define PD10_SGX_BIF_MEM_REQ_MASK  0x000000ffU

static inline int pd10_sgx_reset_drained(unsigned int mfg_idle,
                                        unsigned int outstanding)
{
	return (mfg_idle & 1U) != 0U &&
	       (outstanding & PD10_SGX_BIF_MEM_REQ_MASK) == 0U;
}

/* BIF Page Directory base must be nonzero, 32-bit, and 4 KiB aligned. */
static inline int pd10_sgx_bif_dir_aligned(unsigned long long addr)
{
	return addr != 0ULL && addr <= 0xfffff000ULL && (addr & 0xfffULL) == 0ULL;
}

/* Bits [13:0] of EUR_CR_BIF_INT_STAT indicate BIF page/bus faults (0 = clean). */
static inline int pd10_sgx_bif_fault_clean(unsigned int bif_int_stat)
{
	return (bif_int_stat & PD10_SGX_BIF_FAULT_MASK) == 0U;
}

#define PD10_SGX_BIF_PTE_VALID     0x00000001U
#define PD10_SGX_BIF_TEST_VA       0x00400000U
#define PD10_SGX_EVT_SW_EVENT      0x00004000U

/* 28-bit SGX531 BIF MMU indexing (stock pvrsrvkm.ko SGXReset 0x17ec4, MMU_MapPage 0x191d4). */
static inline unsigned int pd10_sgx_bif_pd_index(unsigned int va)
{
	return (va >> 22) & 0x3fU;
}

static inline unsigned int pd10_sgx_bif_pt_index(unsigned int va)
{
	return (va >> 12) & 0x3ffU;
}

static inline unsigned int pd10_sgx_bif_entry(unsigned long long dma_addr)
{
	if (!pd10_sgx_bif_dir_aligned(dma_addr))
		return 0U;
	return ((unsigned int)dma_addr & 0xfffff000U) | PD10_SGX_BIF_PTE_VALID;
}

/* Stage-4c SGX531 rev 1.1.0 clock-gate and Event-DM register encoding
 * (verified on PD10: CLKGATECTL=0x00055555, CLKGATECTL2=0x00001555 [14-bit],
 *  bringing CLKGATESTATUS from 0x00000000 to 0x00187fff). */
#define PD10_SGX_CLKGATECTL_RUN   0x00055555U
#define PD10_SGX_CLKGATECTL2_RUN  0x00001555U
#define PD10_SGX_CLKGATECTL_AUTO  0x000aaa6aU /* stock libsrv_init.so 0x1778 */
#define PD10_SGX_CLKGATECTL2_AUTO 0x00002aaaU /* stock libsrv_init.so 0x177c (14-bit) */
#define PD10_SGX_USE_DM_EVENT     0x03000000U /* bits [25:24] = 3 (DM_EVENT) */
#define PD10_SGX_SUBMIT_PDS_VA    0x00100000U /* DRM PD[0] submit PDS code page */
#define PD10_SGX_SUBMIT_KICKER_VA 0x00100f00U /* DRM PD[0] submit Event kicker */
#define PD10_SGX_SUBMIT_USE_VA    0x00101000U /* DRM PD[0] submit USSE shader page */
#define PD10_SGX_PDS_TEST_VA      0x00400000U
#define PD10_SGX_EVENT_KICKER_VA  0x00400f00U /* 4B kernel CCB event kicker (libsrv_init.so 0xbe8/0x19d4) */
#define PD10_SGX_USE_TEST_VA      0x00401000U
#define PD10_SGX_OUT_TEST_VA      0x00402000U /* Stage-5a USSE ST -> RAM coherent target (PT[2]) */
#define PD10_SGX_OUT_SENTINEL     0x11111111U
#define PD10_SGX_OUT_MAGIC0       0xdeadbeefU
#define PD10_SGX_OUT_MAGIC1       0x53475831U /* "SGX1" */
#define PD10_SGX_PDS_UNMAPPED_VA  0x00800000U /* unmapped PD index 2 for BIF fetch proof */
#define PD10_SGX_EDM_UNMAPPED_OFF (PD10_SGX_PDS_UNMAPPED_VA - PD10_SGX_PDS_TEST_VA)
#define PD10_SGX_PDS_DOUTU0_EVT   0x0020000fU /* DM_EVENT | USE_CODE_BASE[15] + 0 (libsrv_init.so 0x878) */
#define PD10_SGX_PDS_DOUTU1_EVT   0x04000000U /* stock libsrv_init.so 0x1120 */
#define PD10_SGX_PDS_DOUTU2_EVT   0x00000001U /* 1 USSE task instance (libsrv_init.so 0x1294) */
#define PD10_SGX_PDS_INST_DOUTU   0x07000305U /* verified in stock libsrv_init.so 0x162bc */
#define PD10_SGX_PDS_INST_HALT    0xaf000000U /* verified in stock libsrv_init.so 0x162c0 */
#define PD10_SGX_USE_LIMM_SW_LO   0x00004000U /* LIMM r0, #0x4000 (libsrv_init.so 0x029bc) */
#define PD10_SGX_USE_LIMM_SW_HI   0xfc200000U /* LIMM opcode hi (libsrv_init.so 0x029c0) */
#define PD10_SGX_USE_STR_EVT_LO   0x2000004bU /* STR [0x012C], r0 (libsrv_init.so 0x029c4) */
#define PD10_SGX_USE_STR_EVT_HI   0xfe290000U /* STR opcode hi (libsrv_init.so 0x029c8) */
#define PD10_SGX_EVT_CLEAR_SW     0x80004000U /* MASTER_IRQ | SW_EVENT (pvrsrvkm.ko 0x16ea0) */
#define PD10_SGX_USE_NOP_END_LO   0x00000000U /* NOP.END lo (libGLESv2_mtk.so 0x1ef00/0x2f764) */
#define PD10_SGX_USE_NOP_END_HI   0xf8040140U /* NOP (0xf8000140) | EURASIA_USE1_END bit18 (0x00040000) */
#define PD10_SGX_USE_ST_HI        0xf02a0000U /* ST [rBase+off*4], rData hi (libsrv_init.so 0x03164/0x02ab4) */
#define PD10_SGX_USE_IDF_LO       0x00000000U /* IDF drc0 lo (libsrv_init.so 0x0316c) */
#define PD10_SGX_USE_IDF_HI       0xf8200000U /* IDF drc0 hi (libsrv_init.so 0x0316c) */
#define PD10_SGX_USE_WDF_LO       0x00000000U /* WDF drc0 lo (libsrv_init.so 0x03174) */
#define PD10_SGX_USE_WDF_HI       0xf9200000U /* WDF drc0 hi (libsrv_init.so 0x03174) */
#define PD10_SGX_PDS_INV_CSC      0x00000100U /* EUR_CR_PDS_INV_CSC (libsrv_init.so 0x19c0) */
#define PD10_SGX_DMS_G1           0x00208200U /* 0x0A74 (libsrv_init.so 0x18c0/0x1844) */
#define PD10_SGX_MNE_CTRL         0x00000100U /* 0x04E8 (libsrv_init.so 0x18d4) */
#define PD10_SGX_EDM_CTRL         0x00013c01U /* 0x0A70 (libsrv_init.so 0x1a04/0x1848) */
#define PD10_SGX_DMS_CTRL         0x2204f00fU /* 0x0A58 DMS enable (libsrv_init.so 0x1a14/0x184c) */

/* SGX531: EVENT_PDS_ENABLE is distinct from EVENT_HOST_ENABLE. */
static inline unsigned int pd10_sgx_edm_events(int direct_3d)
{
	return direct_3d ? 0U : PD10_SGX_DMS_CTRL;
}

#define PD10_SGX_BIF_PF_N_RW 0x4000U
#define PD10_SGX_BIF_VA_MASK 0x0ffff000U
#define PD10_SGX_BIF_SB_MASK 0x000001f0U

static inline int pd10_sgx_bif_error(unsigned int status, unsigned int fault)
{
	return fault || !pd10_sgx_bif_fault_clean(status) ||
	       (status & PD10_SGX_BIF_PF_N_RW);
}

static inline int pd10_sgx_3d_result(unsigned int hits, unsigned int status,
				     unsigned int fault)
{
	if (pd10_sgx_bif_error(status, fault))
		return -EIO;
	return hits ? 0 : -ETIMEDOUT;
}

static inline const char *pd10_sgx_mapping_state(int dir_ok, unsigned int pde,
		unsigned int expected, unsigned int pte)
{
	if (!dir_ok)
		return "WRONG_DIR";
	if (!(pde & PD10_SGX_BIF_PTE_VALID))
		return "NO_PDE";
	if (!expected || pde != expected)
		return "WRONG_PT";
	return (pte & PD10_SGX_BIF_PTE_VALID) ? "MAPPED" : "NO_PTE";
}

/* Stage-6a/6b SGX531 TA/3D/PBE IRQ and BIF queue definitions (sgx531defs.h). */
#define PD10_SGX_EVT_TA_TERMINATE 0x00001000U /* EUR_CR_EVENT_STATUS_TA_TERMINATE_MASK */
#define PD10_SGX_EVT_TA_FINISHED  0x00002000U /* EUR_CR_EVENT_STATUS_TA_FINISHED_MASK */
#define PD10_SGX_EVT_PBE_END      0x00040000U /* EUR_CR_EVENT_STATUS_PIXELBE_END_RENDER_MASK */
#define PD10_SGX_EVT_ISP_TILE     0x00800000U /* EUR_CR_EVENT_STATUS_ISP_END_TILE_MASK */
#define PD10_SGX_EVT2_TRIG_3D     0x00000008U /* EUR_CR_EVENT_STATUS2_TRIG_3D_MASK */
#define PD10_SGX_EVT2_TRIG_TA     0x00000010U /* EUR_CR_EVENT_STATUS2_TRIG_TA_MASK */
#define PD10_SGX_BIF_TA_REQ_BASE  0x0c90U     /* EUR_CR_BIF_TA_REQ_BASE */
#define PD10_SGX_BIF_3D_REQ_BASE  0x0cacU     /* EUR_CR_BIF_3D_REQ_BASE */
#define PD10_SGX_BIF_ZLS_REQ_BASE 0x0cb0U     /* EUR_CR_BIF_ZLS_REQ_BASE */
#define PD10_SGX_EVT_3D_MASK \
	(PD10_SGX_EVT_SW_EVENT | PD10_SGX_EVT_TA_FINISHED | PD10_SGX_EVT_PBE_END)
/* Stage-6a/6b SGX530/531 TA/3D/ISP/PBE registers (powervr_sgx sgx530.md/sgx545.py). */
#define PD10_SGX_TA_KICK          0x0200U     /* CR_TA_KICK (VDM/TA start) */
#define PD10_SGX_ISP_BGOBJ        0x04bcU     /* ISP_BGOBJ enable */
#define PD10_SGX_ISP_CTL          0x0400U     /* ISP control */
#define PD10_SGX_ISP_RENDER       0x0404U     /* ISP_RENDER (0=PB render, 3=transfer) */
#define PD10_SGX_ISP_RGN_BASE     0x0408U     /* ISP_RGN_BASE (region headers VA) */
#define PD10_SGX_3D_KICK          0x0428U     /* CR_3D_KICK (ISP/TSP/PBE start) */
#define PD10_SGX_ISP_BGOBJ_ADDR   0x04c4U     /* ISP background object VA */
#define PD10_SGX_USE_INVAL        0x0a08U     /* CR_USE_INVAL */
#define PD10_SGX_PIX_EVT_ADDR     0x0a5cU     /* pixel-event PDS offset */
#define PD10_SGX_PIX_EVT_CFG      0x0a64U     /* pixel-event config (0x4ffe on 530/531) */
#define PD10_SGX_PIX_EVT_CFG_531  0x00004ffeU /* sgx530.md verified value */
#define PD10_SGX_PDS_INV0         0x0ad0U     /* PDS_INV0 (TA-side invalidate) */
#define PD10_SGX_PDS_INV1         0x0ad4U     /* PDS_INV1 (3D-side invalidate) */

/* SGX531 USSE LIMM and 32-bit ST encoders (verified 1:1 against stock libsrv_init.so). */
static inline unsigned int pd10_sgx_use_limm_lo(unsigned int reg, unsigned int imm32)
{
	return ((reg & 0x7fU) << 21) | (imm32 & 0x001fffffU);
}

static inline unsigned int pd10_sgx_use_limm_hi(unsigned int imm32)
{
	return 0xfc200000U | (((imm32 >> 26) & 0x3fU) << 12) | (((imm32 >> 21) & 0x1fU) << 4);
}

static inline unsigned int pd10_sgx_use_st_lo(
	unsigned int base_reg, unsigned int dword_off, unsigned int data_reg)
{
	return 0x80000000U | ((base_reg & 0x7fU) << 14) | ((dword_off & 0x7fU) << 7) | (data_reg & 0x7fU);
}

static inline unsigned int pd10_sgx_use_code_base(unsigned int va, unsigned int dm_bits)
{
	if (va == 0U || (va & 0xffU) != 0U || va >= 0x10000000U)
		return 0U;
	return ((va >> 8) & 0x00ffffffU) | (dm_bits & 0x03000000U);
}
#endif
