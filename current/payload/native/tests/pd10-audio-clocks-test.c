/* SPDX-License-Identifier: GPL-2.0-only */
/* Execute the production clock sequence; only Linux MMIO/polling is doubled.
 * These tests cannot establish the frequency or sound on physical PD10.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <linux/errno.h>

typedef uint32_t u32;
typedef uint64_t resource_size_t;
#define __iomem
#define BIT(n) (1U << (n))

/* Independent hardware model of the MMSYS2 register facts in the pinned
 * MT6575 clock-manager header. CG_CLR is write-one-to-clear, WAY_EN is R/W.
 */
static u32 registers[0x104 / sizeof(u32)];
static u32 blocked_gates, pending_gates;
static unsigned int accesses, cg_writes, way_writes, cg_reads, settle_reads;
static bool block_way;

static size_t mmio_offset(const void *address)
{
	uintptr_t base = (uintptr_t)registers;
	uintptr_t current = (uintptr_t)address;
	assert(current >= base && current <= base + sizeof(registers) - sizeof(u32));
	assert((current - base) % sizeof(u32) == 0);
	return current - base;
}

static u32 readl(const void *address)
{
	size_t offset = mmio_offset(address);
	accesses++;
	if (offset == 0) {
		cg_reads++;
		if (cg_reads >= settle_reads)
			registers[0] &= ~pending_gates;
	}
	assert(offset == 0 || offset == 0x100);
	return registers[offset / sizeof(u32)];
}

static void writel(u32 value, void *address)
{
	size_t offset = mmio_offset(address);
	accesses++;
	if (offset == 8) {
		cg_writes++;
		pending_gates = value & ~blocked_gates;
		if (!settle_reads)
			registers[0] &= ~pending_gates;
	} else {
		assert(offset == 0x100);
		/* WAY_EN may be enabled only after both clock gates read open. */
		assert(!(registers[0] & (BIT(18) | BIT(15))));
		assert(cg_reads > 0);
		way_writes++;
		if (!block_way)
			registers[offset / sizeof(u32)] = value;
	}
}

#define readl_poll_timeout(address, value, condition, delay, timeout) \
	({ unsigned int remaining = (timeout) / (delay) + 1; \
	   int status = -ETIMEDOUT; \
	   do { (value) = readl(address); \
	        if (condition) { status = 0; break; } \
	   } while (--remaining); status; })

#include "pd10-audio-clocks.h"

static void reset(u32 gates, u32 way)
{
	memset(registers, 0, sizeof(registers));
	registers[0] = gates;
	registers[0x100 / sizeof(u32)] = way;
	blocked_gates = pending_gates = 0;
	accesses = cg_writes = way_writes = cg_reads = settle_reads = 0;
	block_way = false;
}

static void ready(u32 gates, u32 way)
{
	u32 expected_gates = gates & ~(BIT(18) | BIT(15));
	assert(pd10_audio_clock_prepare(registers, PD10_TEST_MM2_BYTES) == 0);
	assert(registers[0] == expected_gates);
	assert(registers[0x100 / sizeof(u32)] == (way | BIT(3)));
	assert(cg_writes == 1 && way_writes == 1);
}

int main(void)
{
	unsigned int i;
	const resource_size_t short_ranges[] = {0, 0xc, 0x100, 0x103};
	const u32 unrelated_way = 0xa5a50007;

	/* Size and address are passed from the real unified.dts reg property. */
	assert(PD10_TEST_MM2_BASE + PD10_AUDIO_MM2AXI_OFFSET == 0xc20c0400ULL);
	assert(PD10_TEST_MM2_BYTES == 0x104);
	reset(0xffffffff, unrelated_way);
	ready(0xffffffff, unrelated_way);

	/* Reproduce the omitted-F26M case: core already open is insufficient. */
	reset(0xffffffff & ~BIT(18), unrelated_way);
	ready(0xffffffff & ~BIT(18), unrelated_way);
	reset(0xffffffff & ~BIT(15), unrelated_way);
	ready(0xffffffff & ~BIT(15), unrelated_way);

	/* Warm boot can retain both gates while losing only the audio AXI way. */
	reset(0x12345678 & ~(BIT(18) | BIT(15)), unrelated_way);
	ready(0x12345678 & ~(BIT(18) | BIT(15)), unrelated_way);
	assert(pd10_audio_clock_prepare(registers, PD10_TEST_MM2_BYTES) == 0);
	assert(registers[0] == (0x12345678 & ~(BIT(18) | BIT(15))));
	assert(registers[0x100 / sizeof(u32)] == (unrelated_way | BIT(3)));

	/* A delayed gate transition must complete before touching WAY_EN. */
	reset(0xffffffff, unrelated_way);
	settle_reads = 3;
	ready(0xffffffff, unrelated_way);
	assert(cg_reads >= 3);

	/* Either missing clock prevents the caller from proceeding to AFE/amp. */
	for (i = 0; i < 2; i++) {
		reset(0xffffffff, unrelated_way);
		blocked_gates = i ? BIT(15) : BIT(18);
		assert(pd10_audio_clock_prepare(registers, PD10_TEST_MM2_BYTES) == -EIO);
		assert(registers[0] & blocked_gates);
		assert(way_writes == 0);
		assert(registers[0x100 / sizeof(u32)] == unrelated_way);
		assert((registers[0] & ~(BIT(18) | BIT(15))) ==
		       (0xffffffff & ~(BIT(18) | BIT(15))));
	}

	reset(0xffffffff, unrelated_way);
	block_way = true;
	assert(pd10_audio_clock_prepare(registers, PD10_TEST_MM2_BYTES) == -EIO);
	assert(!(registers[0] & (BIT(18) | BIT(15))));
	assert(registers[0x100 / sizeof(u32)] == unrelated_way);
	assert(way_writes == 1);

	/* The old DT exposes just 12 bytes. Reject it before any MMIO access. */
	for (i = 0; i < sizeof(short_ranges) / sizeof(short_ranges[0]); i++) {
		reset(0xffffffff, unrelated_way);
		assert(!pd10_audio_clock_has_resources(registers, short_ranges[i]));
		assert(pd10_audio_clock_prepare(registers, short_ranges[i]) == -ENODEV);
		assert(accesses == 0);
	}
	reset(0xffffffff, unrelated_way);
	assert(!pd10_audio_clock_has_resources(NULL, PD10_TEST_MM2_BYTES));
	assert(pd10_audio_clock_prepare(NULL, PD10_TEST_MM2_BYTES) == -ENODEV);
	assert(accesses == 0);

	puts("PASS: production audio clocks: CORE+F26M, WAY_EN ordering, delayed/stuck gates, readback failure, unrelated bits, warm boot and MMIO bounds (host model only)");
	return 0;
}
