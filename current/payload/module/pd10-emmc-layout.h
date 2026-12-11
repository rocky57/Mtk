/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_EMMC_LAYOUT_H
#define PD10_EMMC_LAYOUT_H
/* PD10 legacy scatter addresses start at PRELOADER, whereas the old
 * Android mmcblk disk starts at MBR. The 5.19 host exposes unshifted USER
 * sectors. These are three address spaces, not two. See STORAGE-AUDIT.
 * Derive the hidden prefix from the real EXT_CSD, never from card size. */
#define PD10_SCATTER_MBR_BYTES 0x00600000U
#define PD10_MBR_UNKNOWN (~0U)
#define PD10_RAW_EMMC_SECTORS 7634944U
struct pd10_emmc_layout {
 unsigned int raw_sectors,boot_bytes,rpmb_bytes,gp_mult[4];
 unsigned int mbr_lba,user_partition,valid;
};
static inline unsigned int pd10_ext_le24(const unsigned char *p)
{ return (unsigned int)p[0] | (unsigned int)p[1]<<8 | (unsigned int)p[2]<<16; }
static inline void pd10_emmc_decode_layout(const unsigned char *ext,
 struct pd10_emmc_layout *layout)
{
 unsigned int i,other_bytes;
 layout->valid=0;layout->mbr_lba=PD10_MBR_UNKNOWN;
 layout->raw_sectors=pd10_ext_le24(ext+212)|(unsigned int)ext[215]<<24;
 layout->boot_bytes=(unsigned int)ext[226]<<17;
 layout->rpmb_bytes=(unsigned int)ext[168]<<17;
 layout->user_partition=ext[179]&7;
 for(i=0;i<4;i++)layout->gp_mult[i]=pd10_ext_le24(ext+143+i*3);
 /* The shipped PD10 is eMMC v4.41, EXT_CSD revision 5, M4G1FB. Do not
  * silently apply its legacy linear scatter to another geometry. */
 if(ext[192]!=5 || layout->raw_sectors!=PD10_RAW_EMMC_SECTORS ||
    !layout->boot_bytes)return;
 /* The reference vendor code's GP arithmetic is not sufficient evidence
  * for a configured GP layout on this board. Refuse it instead of guessing. */
 for(i=0;i<4;i++)if(layout->gp_mult[i])return;
 other_bytes=2U*layout->boot_bytes+layout->rpmb_bytes;
 if(other_bytes>PD10_SCATTER_MBR_BYTES)return;
 layout->mbr_lba=(PD10_SCATTER_MBR_BYTES-other_bytes)/512U;
 layout->valid=!layout->user_partition;
}
#endif
