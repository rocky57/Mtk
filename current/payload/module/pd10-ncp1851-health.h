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
enum pd10_ncp_status { PD10_NCP_STATUS_UNKNOWN,
 PD10_NCP_STATUS_NOT_CHARGING, PD10_NCP_STATUS_CHARGING,
 PD10_NCP_STATUS_FULL };
static inline enum pd10_ncp_health pd10_ncp1851_health(unsigned int vbat,
 unsigned int temp)
{
 if (vbat > 255U || temp > 255U) return PD10_NCP_UNKNOWN;
 if (vbat & (1U << 6)) return PD10_NCP_OVERVOLTAGE;
 if (temp & (1U << 3)) return PD10_NCP_OVERHEAT;
 return PD10_NCP_UNKNOWN;
}
/* NCP1851/D Rev.6, Table 6 (STATUS 0x00 STATE[7:4], CTRL1 0x01 CHG_EN bit 6):
 * 0=Off, 1=Wait+STBY, 2=Safe Charge, 3=Pre-Charge, 4=Full Charge,
 * 5=Voltage Charge, 6=Charge Done, 7=DPP. Read-only mapping; no writes. */
static inline enum pd10_ncp_status pd10_ncp1851_status(unsigned int status,
 unsigned int ctrl1)
{
 if (status > 255U || ctrl1 > 255U) return PD10_NCP_STATUS_UNKNOWN;
 if (!(ctrl1 & (1U << 6))) return PD10_NCP_STATUS_NOT_CHARGING;
 switch (status >> 4) {
 case 2:
 case 3:
 case 4:
 case 5:
  return PD10_NCP_STATUS_CHARGING;
 case 6:
  return PD10_NCP_STATUS_FULL;
 case 0:
 case 1:
 case 7:
  return PD10_NCP_STATUS_NOT_CHARGING;
 default:
  return PD10_NCP_STATUS_UNKNOWN;
 }
}
/* PD10 2-wire pack has no NTC (NTC_PRESENT=0), so MT6329 ro_baton_undet
 * can read 1 during active STATE=4 charging; a valid VBAT ADC sample
 * (2500..4600 mV) confirms battery presence. */
static inline int pd10_mt6329_battery_present(int baton_present, int sample_mv)
{
 if (sample_mv >= 2500 && sample_mv <= 4600)
  return 1;
 return baton_present;
}
#endif
