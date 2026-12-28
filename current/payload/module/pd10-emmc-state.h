/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_EMMC_STATE_H
#define PD10_EMMC_STATE_H
#include "pd10-emmc-layout.h"
/* ANDROID begins at sector 96032 relative to the stock MBR-based disk.
 * Convert to the unshifted USER device with the validated EXT_CSD-derived
 * mbr_lba. First 128 MiB immutable SYSTEM; 1 MiB scratch; 383 MiB state.
 * No partition table, boot, recovery, calibration or SYSTEM image writes. */
#define PD10_SYSTEM_REL_SECTOR 96032U
#define PD10_SYSTEM_SECTORS 1048576U
#define PD10_SQUASH_SECTORS 262144U
#define PD10_SCRATCH_REL_SECTOR (PD10_SYSTEM_REL_SECTOR+PD10_SQUASH_SECTORS)
#define PD10_STATE_REL_SECTOR (PD10_SCRATCH_REL_SECTOR+2048U)
#define PD10_END_REL_SECTOR (PD10_SYSTEM_REL_SECTOR+PD10_SYSTEM_SECTORS)
#define PD10_PROBE_SECTORS 8U
static inline int pd10_emmc_capacity_ok(unsigned int sectors)
{ return sectors==PD10_RAW_EMMC_SECTORS; }
static inline int pd10_emmc_write_ok_at(int enabled,int user,int blockaddr,int cache_off,
 unsigned int capacity,unsigned int op,unsigned int arg,unsigned int blksz,
 unsigned int blocks,int dma,unsigned int mbr_lba)
{
 unsigned int scratch,state,end;
 if(!enabled || !user || !blockaddr || !cache_off || !pd10_emmc_capacity_ok(capacity) || blksz!=512 || !blocks || blocks>32)return 0;
 if(!((op==24&&blocks==1)||(op==25&&blocks>1&&(dma||blocks<=16))))return 0;
 /* Reject unknown/unbounded mapping before adding, then check every end.
  * A zero MBR LBA can be a real layout; it is not an implicit fallback. */
 if(mbr_lba>PD10_SCATTER_MBR_BYTES/512U || PD10_END_REL_SECTOR>capacity-mbr_lba)return 0;
 scratch=mbr_lba+PD10_SCRATCH_REL_SECTOR;
 state=mbr_lba+PD10_STATE_REL_SECTOR;
 end=mbr_lba+PD10_END_REL_SECTOR;
 if(arg>=scratch&&arg<scratch+PD10_PROBE_SECTORS)
  return blocks<=scratch+PD10_PROBE_SECTORS-arg;
 return arg>=state&&arg<end&&blocks<=end-arg;
}
/* RECOVERY partition: legacy linear 0x013E0000..0x019E0000 (6 MiB).
 * Relative to MBR (0x00600000): 0x00DE0000 / 512 = sector 28416, 12288 sectors.
 * Strictly disjoint from PRELOADER/MBR/BOOTIMG (<28416) and ANDROID (>=96032). */
#define PD10_RECOVERY_REL_SECTOR 28416U
#define PD10_RECOVERY_SECTORS    12288U
#define PD10_RECOVERY_END_REL    (PD10_RECOVERY_REL_SECTOR+PD10_RECOVERY_SECTORS)
static inline int pd10_emmc_recovery_write_ok_at(int unlocked,int user,int blockaddr,int cache_off,
 unsigned int capacity,unsigned int op,unsigned int arg,unsigned int blksz,
 unsigned int blocks,int dma,unsigned int mbr_lba)
{
 unsigned int start,end;
 if(!unlocked || !user || !blockaddr || !cache_off || !pd10_emmc_capacity_ok(capacity) || blksz!=512 || !blocks || blocks>32)return 0;
 if(!((op==24&&blocks==1)||(op==25&&blocks>1&&(dma||blocks<=16))))return 0;
 if(mbr_lba>PD10_SCATTER_MBR_BYTES/512U || PD10_RECOVERY_END_REL>capacity-mbr_lba)return 0;
 start=mbr_lba+PD10_RECOVERY_REL_SECTOR;
 end=mbr_lba+PD10_RECOVERY_END_REL;
 return arg>=start&&arg<end&&blocks<=end-arg;
}
/* Full-system OTA gate (opt-in via sysfs ota_full_unlock):
 * - BOOTIMG: legacy linear 0x00DE0000..0x013E0000 (6 MiB) -> MBR+16128, 12288 sectors.
 * - SYSTEM SquashFS: first 128 MiB of ANDROID -> MBR+96032, 262144 sectors (preserves scratch+ext4 state). */
#define PD10_BOOTIMG_REL_SECTOR  16128U
#define PD10_BOOTIMG_SECTORS     12288U
#define PD10_BOOTIMG_END_REL     (PD10_BOOTIMG_REL_SECTOR+PD10_BOOTIMG_SECTORS)
#define PD10_SQUASH_END_REL      (PD10_SYSTEM_REL_SECTOR+PD10_SQUASH_SECTORS)
static inline int pd10_emmc_full_ota_write_ok_at(int unlocked,int user,int blockaddr,int cache_off,
 unsigned int capacity,unsigned int op,unsigned int arg,unsigned int blksz,
 unsigned int blocks,int dma,unsigned int mbr_lba)
{
 unsigned int b_start,b_end,s_start,s_end;
 if(!unlocked || !user || !blockaddr || !cache_off || !pd10_emmc_capacity_ok(capacity) || blksz!=512 || !blocks || blocks>32)return 0;
 if(!((op==24&&blocks==1)||(op==25&&blocks>1&&(dma||blocks<=16))))return 0;
 if(mbr_lba>PD10_SCATTER_MBR_BYTES/512U || PD10_SQUASH_END_REL>capacity-mbr_lba)return 0;
 b_start=mbr_lba+PD10_BOOTIMG_REL_SECTOR;
 b_end=mbr_lba+PD10_BOOTIMG_END_REL;
 s_start=mbr_lba+PD10_SYSTEM_REL_SECTOR;
 s_end=mbr_lba+PD10_SQUASH_END_REL;
 if(arg>=b_start&&arg<b_end&&blocks<=b_end-arg)return 1;
 return arg>=s_start&&arg<s_end&&blocks<=s_end-arg;
}
#endif
