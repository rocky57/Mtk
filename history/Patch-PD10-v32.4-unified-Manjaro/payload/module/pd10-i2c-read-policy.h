/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_I2C_READ_POLICY_H
#define PD10_I2C_READ_POLICY_H
/* Auxiliary addresses on physical I2C0 only. Combined register-address
 * write + read, and optional BMA250 mode-only writes. Avoid read-to-clear IRQ banks. */
static inline int pd10_aux_read_ok(unsigned int addr,unsigned int reg,unsigned int len)
{
 if(addr==0x36)return len==1&&(reg==0||reg==1||reg==2||reg==7||reg==8||reg==9||reg==0x0f||reg==0x10);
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
#endif
