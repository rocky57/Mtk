/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_SGX_FAZA2_H
#define PD10_SGX_FAZA2_H

#ifdef __KERNEL__
#include <linux/types.h>
typedef u32 pd10_f2_u32;
#else
#include <stdint.h>
typedef uint32_t pd10_f2_u32;
#endif

#define PD10_SGX_CTX_MAX          8U
#define PD10_SGX_SHADER_MAX_WORDS 32U /* up to 16 64-bit USSE instructions */

/*
 * Validate userspace USSE fragment shader words before loading into the
 * Stage 6 object slot (64x64 PBE render).
 *
 * Safety rules:
 * - Non-empty, even dword count, <= PD10_SGX_SHADER_MAX_WORDS.
 * - Forbid arbitrary memory store (ST: hi[31:25] == 0x78, i.e. 0xf0..0xf1)
 *   and register/MMIO store (STR: hi[31:25] == 0x7f, i.e. 0xfe..0xff).
 * - Require EURASIA_USE1_END (bit 18 = 0x00040000) on the final instruction
 *   so the USSE task always terminates cleanly without runaway execution.
 */
static inline int pd10_sgx_shader_valid(const pd10_f2_u32 *words, pd10_f2_u32 dwords)
{
	pd10_f2_u32 i;

	if (!words || dwords < 2U || dwords > PD10_SGX_SHADER_MAX_WORDS || (dwords & 1U))
		return 0;
	for (i = 0; i < dwords; i += 2U) {
		pd10_f2_u32 hi = words[i + 1U];
		pd10_f2_u32 op7 = hi >> 25;

		if (op7 == 0x78U || op7 == 0x7fU)
			return 0;
	}
	if ((words[dwords - 1U] & 0x00040000U) == 0U)
		return 0;
	return 1;
}

/* Wrap-safe monotonic fence comparison (true when completed >= target). */
static inline int pd10_sgx_fence_reached(pd10_f2_u32 completed, pd10_f2_u32 target)
{
	if (!target)
		return 1;
	return (int)(completed - target) >= 0;
}

/* Map 1-based ctx_id to 0-based slot index, or -1 if out of range. */
static inline int pd10_sgx_ctx_slot(pd10_f2_u32 ctx_id)
{
	if (!ctx_id || ctx_id > PD10_SGX_CTX_MAX)
		return -1;
	return (int)(ctx_id - 1U);
}

#endif
