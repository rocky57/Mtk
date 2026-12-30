/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_READ_POLICY_H
#define PD10_READ_POLICY_H
#define PD10_SAFE_HZ 1000000U
#define PD10_READ_BLOCKS 16U
static inline unsigned int pd10_emmc_pio_blocks(unsigned int cap,int wide)
{ return wide||cap<=PD10_SAFE_HZ?1U:PD10_READ_BLOCKS; }
static inline unsigned int pd10_read_cap(unsigned int requested,unsigned int limit)
{
 if(requested<PD10_SAFE_HZ)return PD10_SAFE_HZ;
 return requested>limit?limit:requested;
}
static inline unsigned int pd10_read_step(unsigned int rate,unsigned int goal)
{
 unsigned int next=rate<2000000U?2000000U:rate<4000000U?4000000U:rate<8000000U?8000000U:rate<12000000U?12000000U:rate<25000000U?25000000U:26000000U;
 return next>goal?goal:next;
}
static inline int pd10_read_multi_count(int ready,int reading,int blocks)
{
 if(blocks<=1)return blocks;
 if(!ready||!reading)return 1;
 return blocks>(int)PD10_READ_BLOCKS?(int)PD10_READ_BLOCKS:blocks;
}
#endif
