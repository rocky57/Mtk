/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_SGX_POLICY_H
#define PD10_SGX_POLICY_H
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
#endif
