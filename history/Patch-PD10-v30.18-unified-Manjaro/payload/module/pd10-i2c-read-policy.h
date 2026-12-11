/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_I2C_READ_POLICY_H
#define PD10_I2C_READ_POLICY_H
/* Auxiliary addresses on physical I2C0 only. Combined register-address
 * write + read, no register data writes. NCP interrupt banks 3..6 are
 * read-to-clear and are sampled exclusively by the cached fault worker. */
static inline int pd10_aux_read_ok(unsigned int addr,unsigned int reg,unsigned int len)
{
 if(addr==0x36)return len==1&&(reg<=9||reg==0x0e||reg==0x0f||reg==0x10||reg==0x11||reg==0x12);
 if(addr==0x18)return (len==1&&(reg==0||reg==0x0f||reg==0x11))||(reg==2&&len==6);
 return 0;
}
#endif
