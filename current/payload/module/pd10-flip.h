/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_FLIP_H
#define PD10_FLIP_H
/* Caller holds both coherent allocations through retirement. Zero restores fb0. */
int pd10_dpi_flip(u32 address, u32 *sequence);
#endif
