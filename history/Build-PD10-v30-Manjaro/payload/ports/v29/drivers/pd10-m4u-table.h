/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_M4U_TABLE_H
#define PD10_M4U_TABLE_H
#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/errno.h>
#else
#include <stdint.h>
#include <stddef.h>
#include <errno.h>
typedef uint32_t u32; typedef uint64_t u64;
#endif
#define M4U_APERTURE (1ULL<<30)
#define M4U_PAGE 4096U
#define M4U_ENTRIES (M4U_APERTURE/M4U_PAGE)
static inline int pd10_range(u64 iova,u64 pa,u64 len)
{
 if(!len || ((iova|pa|len)&(M4U_PAGE-1)) || iova>=M4U_APERTURE || len>M4U_APERTURE-iova || pa>= (1ULL<<32) || len>(1ULL<<32)-pa) return -EINVAL;
 return 0;
}
/* Caller serializes table access and stops all DMA before editing.
 * flags come from a validated hardware descriptor format, not a Linux IOMMU prot mask. */
static inline int pd10_map_table(u32 *t,u64 iova,u64 pa,u64 len,u32 flags)
{
 u64 i,n=len/M4U_PAGE,off=iova/M4U_PAGE;
 if(pd10_range(iova,pa,len)||(flags&~0xfffU)||(flags&3)!=2) return -EINVAL;
 for(i=0;i<n;i++) if(t[off+i]) return -EEXIST;
 for(i=0;i<n;i++) t[off+i]=(u32)(pa+i*M4U_PAGE)|flags;
 return 0;
}
static inline int pd10_unmap_table(u32 *t,u64 iova,u64 len)
{
 u64 i,n=len/M4U_PAGE,off=iova/M4U_PAGE;
 if(pd10_range(iova,0,len)) return -EINVAL;
 for(i=0;i<n;i++) if(!t[off+i]) return -ENOENT;
 for(i=0;i<n;i++) t[off+i]=0;
 return 0;
}
#endif
