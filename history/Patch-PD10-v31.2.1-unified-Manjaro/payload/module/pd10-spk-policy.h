/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_SPK_POLICY_H
#define PD10_SPK_POLICY_H
/* From the original PD10 kernel, upmu_* wrappers / Speaker_Init.
 * Only speaker fields in MT6329 bank1. Never touch protection, trim data,
 * battery, charging, regulator voltage or unrelated clock bits. */
static inline unsigned int pd10_spk_mask(unsigned int reg)
{
 switch(reg){
 case 0x15:return 0x02; /* speaker clock PDN */
 case 0x46:case 0x4c:return 0x15; /* enable, class mode, trim enable */
 case 0x47:case 0x4d:return 0x07; /* volume */
 case 0x4b:case 0x51:return 0x40; /* receiver path */
 case 0x55:return 0x0c; /* voice bypass analog gain */
 default:return 0;
 }
}
static inline int pd10_spk_update_ok(unsigned int reg,unsigned int old,unsigned int new)
{
 unsigned int m=pd10_spk_mask(reg);
 return m && old<=255 && new<=255 && !((old^new)&~m);
}
#endif
