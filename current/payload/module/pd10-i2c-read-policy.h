/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_I2C_READ_POLICY_H
#define PD10_I2C_READ_POLICY_H
/* Auxiliary addresses on physical I2C0 only. Combined register-address
 * write + read, and optional BMA250 mode-only writes. Avoid read-to-clear IRQ banks. */
static inline int pd10_aux_read_ok(unsigned int addr,unsigned int reg,unsigned int len)
{
 if(addr==0x36)return len==1&&(reg==0||reg==1||reg==2||reg==7||reg==8||reg==9||reg==0x0e||reg==0x0f||reg==0x10);
 if(addr==0x18)return (len==1&&(reg==0||reg==0x0f||reg==0x11))||(reg==2&&len==6);
 return 0;
}
/* BMA250 PMU_LPW: only mode bits, never modify sleep duration or range.
 * Chip identity must be read from the same locked adapter. */
static inline int pd10_bma_mode_ok(unsigned int addr,unsigned int reg,
 unsigned int id,unsigned int old,unsigned int next)
{
 return addr==0x18&&reg==0x11&&id==3&&old<=255&&next<=255&&
        !((old^next)&~0xc0U)&&((next&0xc0U)!=0xc0U);
}
/* NCP1851 opt-in charging keepalive: strictly allow ONLY the stock PD10
 * profile captured on hardware (boot-c87b0018: CTRL1=4c, CTRL2=23, IBAT=66,
 * MISC=77) plus CTRL1 TCHG_RST watchdog kick (0x4e) and standard 4.200 V
 * VBAT_SET (0x0e = 0x24 = 3.300 V + 36 * 25 mV, replacing 3.600 V POR 0x0c).
 * Never allows REG_RST, OTG, WDTO_DIS, CHGTO_DIS, FCTRY_MOD, VBAT_SET != 0x24,
 * or IRQ banks 03..06. */
static inline int pd10_ncp1851_write_ok(unsigned int addr,unsigned int reg,
 unsigned int val)
{
 if(addr!=0x36||val>255U)return 0;
 if(reg==0x01U)return val==0x4cU||val==0x4eU;
 if(reg==0x02U)return val==0x23U;
 if(reg==0x0eU)return val==0x24U;
 if(reg==0x0fU)return val==0x66U;
 if(reg==0x10U)return val==0x77U;
 return 0;
}
#endif
