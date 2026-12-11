#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "../drivers/pd10-m4u-table.h"
int main(void) {
 u32 *t=calloc(M4U_ENTRIES,sizeof(*t)); assert(t);
 assert(pd10_map_table(t,0x1000,0x200000,8192,2)==0);
 assert(t[1]==0x200002 && t[2]==0x201002);
 assert(pd10_map_table(t,0,0x300000,8192,2)==-EEXIST && !t[0]);
 assert(pd10_unmap_table(t,0,8192)==-ENOENT && t[1]);
 assert(pd10_unmap_table(t,0x1000,8192)==0 && !t[1] && !t[2]);
 assert(pd10_map_table(t,M4U_APERTURE-4096,0xfffff000,4096,2)==0);
 assert(t[M4U_ENTRIES-1]==0xfffff002);
 assert(pd10_map_table(t,M4U_APERTURE-4096,0,8192,2)==-EINVAL);
 assert(pd10_map_table(t,0,0xfffff000,8192,2)==-EINVAL);
 assert(pd10_map_table(t,1,0,4096,2)==-EINVAL);
 assert(pd10_map_table(t,0,0,0,2)==-EINVAL);
 assert(pd10_map_table(t,0,0,4096,1)==-EINVAL);
 assert(pd10_map_table(t,0,0,4096,0x1002)==-EINVAL);
 free(t); puts("PASS: map/unmap, atomic collision rejection, boundaries, invalid descriptors");
}
