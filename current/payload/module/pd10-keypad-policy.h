/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_KEYPAD_POLICY_H
#define PD10_KEYPAD_POLICY_H
/* MT6575 vendor kpd.c: four 16-bit banks and eight bits in bank 4,
 * active-low. Board-specific key assignments are supplied by DT. */
#define PD10_KPD_BANKS 5
#define PD10_KPD_KEYS 72
static inline unsigned int pd10_kpd_mask(unsigned int bank)
{ return bank < 4 ? 0xffffU : bank == 4 ? 0xffU : 0U; }
static inline unsigned int pd10_kpd_pressed(unsigned int sample,unsigned int bit)
{ return !(sample & (1U << bit)); }
/* Stock MT6329 bank0 CHRSTATUS (0x09), PWRKEY_DEB bit 3, 0=pressed. */
static inline unsigned int pd10_powerkey_pressed(unsigned int status)
{ return !(status & (1U << 3)); }
#endif
