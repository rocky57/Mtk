/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_NCP1851_HEALTH_H
#define PD10_NCP1851_HEALTH_H
/* NCP1851/D Rev.6, pp.19/26: VBAT_SNS (08) and TEMP_SNS (09)
 * are live read-only sense registers, unlike IRQ registers 03..06.
 * Only unambiguous hard faults are reported. The BSP names of the NTC
 * comparator bits do not establish their fault polarity or board wiring.
 * No GOOD/COLD/battery-temperature claim can be made from these snapshots.
 * TSD describes the charger die, not a measured battery temperature.
 * TM1/TM2/TWARN thermal regulation alone is not thermal shutdown.
 * No register writes. */
enum pd10_ncp_health { PD10_NCP_UNKNOWN,
 PD10_NCP_OVERVOLTAGE, PD10_NCP_OVERHEAT };
static inline enum pd10_ncp_health pd10_ncp1851_health(unsigned int vbat,
 unsigned int temp)
{
 if (vbat > 255U || temp > 255U) return PD10_NCP_UNKNOWN;
 if (vbat & (1U << 6)) return PD10_NCP_OVERVOLTAGE;
 if (temp & (1U << 3)) return PD10_NCP_OVERHEAT;
 return PD10_NCP_UNKNOWN;
}
#endif
