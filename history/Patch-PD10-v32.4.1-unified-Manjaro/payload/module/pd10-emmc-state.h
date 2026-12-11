/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_EMMC_STATE_H
#define PD10_EMMC_STATE_H
/* Stock ANDROID: physical USER sector 96032, size 1048576 sectors.
 * First 128 MiB immutable SYSTEM; 1 MiB scratch; remaining 383 MiB state.
 * All arithmetic in 512-byte sectors. Never allow partition table, boot,
 * recovery, calibration, system image, or other partition writes. */
#define PD10_SYSTEM_SECTOR 96032U
#define PD10_SYSTEM_SECTORS 1048576U
#define PD10_SQUASH_SECTORS 262144U
#define PD10_SCRATCH_SECTOR (PD10_SYSTEM_SECTOR+PD10_SQUASH_SECTORS)
#define PD10_STATE_SECTOR (PD10_SCRATCH_SECTOR+2048U)
#define PD10_END_SECTOR (PD10_SYSTEM_SECTOR+PD10_SYSTEM_SECTORS)
#define PD10_PROBE_SECTORS 8U
static inline int pd10_emmc_capacity_ok(unsigned int sectors)
{ return sectors==7606528U || sectors==7634944U; }
static inline int pd10_emmc_write_ok(int enabled,int user,int blockaddr,int cache_off,
 unsigned int capacity,unsigned int op,unsigned int arg,unsigned int blksz,
 unsigned int blocks,int dma)
{
 if(!enabled || !user || !blockaddr || !cache_off || !pd10_emmc_capacity_ok(capacity) || blksz!=512 || !blocks || blocks>32)return 0;
 if(!((op==24&&blocks==1)||(op==25&&blocks>1&&dma)))return 0;
 /* Subtract only after bounds checks, so wraparound cannot grant access. */
 if(arg>=PD10_SCRATCH_SECTOR&&arg<PD10_SCRATCH_SECTOR+PD10_PROBE_SECTORS)
  return blocks<=PD10_SCRATCH_SECTOR+PD10_PROBE_SECTORS-arg;
 return arg>=PD10_STATE_SECTOR&&arg<PD10_END_SECTOR&&blocks<=PD10_END_SECTOR-arg;
}
#endif
