/* SPDX-License-Identifier: GPL-2.0-only */
/* MT6575 SGX531, Android DDK 1.8@789263. Relocatable input for host TA.
 * No firmware execution, physical addresses, user MMIO or raw kick ioctl.
 * Hardware context and heap bindings must be provided before execution. */
#ifndef PD10_TA_H
#define PD10_TA_H
#define TA_PAGES 768U
#define TA_TABLE_WORDS 16384U
#define TA_POOL 0x20000U
#define TA_BYTES (TA_POOL+4096U*TA_PAGES)
#define TA_STREAM 0x10100U
#define TA_VERTICES 0x11000U
#define TA_INDICES 0x12000U
#define TA_STATE_PDS 0x13000U
#define TA_VERTEX_PDS 0x14000U
#define TA_FLUSH_PDS 0x15000U
#define TA_END_PDS 0x16000U
#define TA_DESCRIPTOR 0x10000U
struct ta_packet {
 uint32_t base,first,pages,stream_va,vertex_va,index_va;
 uint32_t vertex_count,index_count,words,te[8];
};
struct ta_program {
 uint32_t attributes,temps,outputs,available,reserved_pa,pds_base;
 uint32_t state_bytes,state_words,vertex_bytes,flush_bytes,end_bytes;
};

/* libsrv_um.so fd8c..10018. DPM links are page numbers relative to
 * BIF_TA_REQ_BASE. High half is prev, low half is next. */
static int ta_freelist(uint32_t *table,uint32_t *desc,uint32_t va,
                       uint32_t first,uint32_t pages)
{
 if(!table||!desc||!first||pages<=477||first>=TA_TABLE_WORDS||
    pages>TA_TABLE_WORDS-first||(va&4095)||va>=0x10000000)return 0;
 memset(table,0xff,TA_TABLE_WORDS*sizeof(*table));
 uint32_t last=first+pages-1;
 for(uint32_t i=first;i<=last;i++)
  table[i]=((i==first?0xffffU:i-1)<<16)|(i==last?0xffffU:i+1);
 memset(desc,0,15*sizeof(*desc));
 desc[1]=pages;
 desc[2]=desc[6]=(last<<16)|first;
 desc[3]=desc[7]=(last-1)<<16;
 desc[4]=va;
 desc[11]=pages+16;
 desc[12]=pages-477;
 desc[13]=pages+16;
 desc[14]=desc[12]>473?desc[12]-473:0;
 return 1;
}

static int ta_links_ok(const uint32_t *t,uint32_t first,uint32_t pages)
{
 if(!t||!pages||!first||first>=TA_TABLE_WORDS||pages>TA_TABLE_WORDS-first)return 0;
 for(uint32_t i=0;i<pages;i++){
  uint32_t word=t[first+i];
  if((word>>16)!=(i?first+i-1:0xffffU)||
     (word&65535)!=(i+1==pages?0xffffU:first+i+1))return 0;
 }
 return 1;
}

/* Device-specific packing at libGLESv2_mtk.so 7c40..7d08. The MTK
 * batch cap is eight. Fields in word 5 begin at bits 8, 23 and 25. */
static int ta_task(const struct ta_program *p,uint32_t *w2,uint32_t *w4,uint32_t *w5)
{
 if(!p||!p->attributes||p->attributes>128||p->temps>128||
    !p->outputs||p->outputs>64||p->reserved_pa>65535||p->available>65535)return 0;
 uint32_t rows=p->attributes+p->temps;
 if(!((rows+3)&4))rows+=4;
 rows=(rows+3)&~3U;
 uint32_t overhead=126+((p->reserved_pa+31)&~31U);
 if(p->available<=overhead)return 0;
 uint32_t batch=(p->available-overhead)/3/rows;
 if(!batch)return 0;
 if(batch>8)batch=8;
 uint32_t out=(p->outputs+3)&~3U;
 uint32_t task=out*12<=64?batch:64/out;
 if(task>batch)task=batch;
 *w2=(batch-1)<<28;
 *w4=(task-1)<<28;
 *w5=((out/4)<<25)|((task>4?3:task-1)<<23)|((rows/4)<<8);
 return 1;
}

#define TA_USE 0x17000U
#define TA_STATE_DATA 0x18000U

#define TA_PIXEL_USE 0x19000U
#define TA_PIXEL_PDS 0x1a000U
#define TA_MTE_WORDS 11U

/* MTK GLES2 19fc0..1a064, 81d0..82d4 (clip dirty, depth writes off).
 * 7f0c..81b0 supplies the three pixel task words. Pixel USE base 0
 * and vertex USE base 10 must be bound separately by the scheduler.
 * This is a solid draw, with one constant per draw, no UV iterator. */
static void ta_solid_state(uint32_t *mem,uint32_t va,uint32_t heap,uint32_t rgba,
                           uint32_t cols,uint32_t rows)
{
 uint32_t *s=mem+TA_STATE_DATA/4;
 uint32_t *secondary=mem+TA_PIXEL_PDS/4,*primary=secondary+32;
 uint32_t *use=mem+TA_PIXEL_USE/4;
 uint32_t offset=(va+TA_PIXEL_PDS-heap)>>4;
 secondary[0]=0x400;
 secondary[1]=4;
 secondary[12]=0x07000305;
 secondary[13]=0xaf000000;
 primary[1]=4;
 primary[16]=0x07000305;
 primary[17]=0xaf000000;
 use[0]=rgba&0x1fffffU;
 use[1]=0xfca40001U|((rgba>>26)<<12)|(((rgba>>21)&31)<<4);
 use[17]=0xf8040140;
 s[0]=0xd4c1;
 s[1]=0x01d00000;
 s[2]=(3U<<26)|offset;
 s[3]=0x20030001;
 s[4]=(4U<<26)|(offset+8);
 s[5]=0x80000000U|(cols-1);
 s[6]=rows-1;
 s[7]=0x04001000;
 s[8]=0x10000;
 s[9]=s[10]=0;
}

/* DOUTU for a single vertex heap (base register 10, 512 KiB).
 * MTK GLES2 305a8..30608. Offsets are relative to TA_USE. */
static uint32_t ta_doutu(uint32_t offset)
{
 return 10U|((offset<<4)&0x7ff00U)|((offset>>11)&0xf0U);
}

/* Position-only program. The MTE state payload is a separate input.
 * PDS data precedes code. All branches here stay within the same GEM. */
static int ta_bind(uint32_t *mem,uint32_t va,const struct ta_program *p,
                   uint32_t cols,uint32_t rows)
{
 if(p->state_bytes!=48||p->state_words!=TA_MTE_WORDS||p->vertex_bytes!=32||
    p->flush_bytes!=16||p->end_bytes!=48||p->attributes!=4||
    p->temps||p->outputs!=4)return 0;
 /* Stock 3701c MOV o0,pa0 (repeat four), 36b64 EMIT.
  * GLES1 35950 also contains this EMIT pair. */
 const uint32_t vertex[]={0xa0000000,0x28a13001,0xa0200000,0xfb275000};
 const uint32_t flush[]={0,0xf8040140};
 /* 37088 emits two or eleven state words. */
 const uint32_t end[]={0xa0000000,0x28a11001,0xa0200100,0xfb2f4000};
 const uint32_t state[]={0xa0000000,0x28a1a001,0xa0200580,0xfb2f4000};
 /* GLES2 35bec, 34c24, 365c8, 31d70 and template at 4eb84. */
 const uint32_t vp[]={va+TA_VERTICES,3,16,0,ta_doutu(0),0,0,0,
  0x67800072,0x2f032343,0x030403e5,0xaf000000};
 const uint32_t fp[]={ta_doutu(64),0,0,0,0x07000345,0xaf000000};
 const uint32_t ep[]={0x2000,0,0,0,((cols-1)<<16)|(rows-1),0x100,0,0,
  ta_doutu(128),0,0,0,0x07030346,0x07070346,0x07080345,0xaf000000};
 const uint32_t sp[]={va+TA_STATE_DATA,0x140000a,0,0,0,0,0,0,
  ta_doutu(192)|0x200000,0,0,0,0x87000000,0x90000006,0x07000203,
  0x87040000,0x90000006,0x07040203,0x07080305,0xaf000000};
 memcpy(mem+TA_USE/4,vertex,sizeof vertex);
 memcpy(mem+(TA_USE+64)/4,flush,sizeof flush);
 memcpy(mem+(TA_USE+128)/4,end,sizeof end);
 memcpy(mem+(TA_USE+192)/4,state,sizeof state);
 memcpy(mem+TA_VERTEX_PDS/4,vp,sizeof vp);
 memcpy(mem+TA_FLUSH_PDS/4,fp,sizeof fp);
 memcpy(mem+TA_END_PDS/4,ep,sizeof ep);
 memcpy(mem+TA_STATE_PDS/4,sp,sizeof sp);
 return 1;
}

/* Stock state 30a28, draw 33180, termination 33768. The caller must
 * bind the program heaps and load the DPM context before scheduling. */
static int ta_pack(uint32_t *mem,uint32_t bytes,uint32_t va,
                   const struct pd10_rect *r,uint32_t count,
                   const struct ta_program *p,bool triangle,struct ta_packet *out)
{
 uint32_t w2,w4,w5;
 const uint32_t width=triangle?64:1024,height=triangle?64:600;
 const uint32_t cols=width/16,rows=(height+15)/16;
 if(!mem||!out||!r||!count||count>PD10_RECT_MAX||(triangle&&count!=1)||bytes<TA_BYTES||
    (va&4095)||va<0x400000||va>0x0f000000-TA_BYTES||
    !ta_task(p,&w2,&w4,&w5)||(p->pds_base&15)||p->pds_base>va+TA_STATE_PDS||!p->state_words||p->state_words>256)return 0;
 uint32_t sizes[]={p->state_bytes,p->vertex_bytes,p->flush_bytes,p->end_bytes};
 for(unsigned i=0;i<4;i++)if(!sizes[i]||sizes[i]>1008||(sizes[i]&15))return 0;
 for(unsigned i=0;i<count;i++)
  if(r[i].rgba!=r[0].rgba||!r[i].w||!r[i].h||r[i].x>=width||r[i].y>=height||
     r[i].w>width-r[i].x||r[i].h>height-r[i].y)return 0;
 struct ta_packet a={.base=va&0xff00000U,.pages=TA_PAGES,
  .stream_va=va+TA_STREAM,.vertex_va=va+TA_VERTICES,.index_va=va+TA_INDICES,
  .vertex_count=triangle?3:count*4,.index_count=triangle?3:count*6,.words=13};
 a.first=(va+TA_POOL-a.base)>>12;
 memset(mem,0,TA_POOL);
 if(!ta_bind(mem,va,p,cols,rows))return 0;
 ta_solid_state(mem,va,p->pds_base,r[0].rgba,cols,rows);
 if(!ta_freelist(mem,mem+TA_DESCRIPTOR/4,va,a.first,a.pages))return 0;
 uint32_t *v=mem+TA_VERTICES/4,*idx=mem+TA_INDICES/4;
 for(uint32_t i=0;i<count;i++){
  /* Float32 screen position, z=0.5,w=1. Packed RGBA in a parallel array. */
  for(unsigned k=0;k<(triangle?3U:4U);k++){
   float pos[4]={(float)(r[i].x+(k&1?r[i].w:0)),
                 (float)(r[i].y+(k&2?r[i].h:0)),0.5f,1.0f};
   memcpy(v+16*i+4*k,pos,sizeof pos);
   v[4*a.vertex_count+4*i+k]=r[i].rgba;
  }
  uint32_t n=4*i;
  idx[i*3]=(n+2)|((n+1)<<16);
  idx[i*3+1]=triangle?n:n|((n+1)<<16);
  if(!triangle)idx[i*3+2]=(n+2)|((n+3)<<16);
 }
 /* MTK GLES2 32d7c..32d84 and 336ec subtract the PDS heap base. */
 uint32_t *s=mem+TA_STREAM/4;
 s[0]=0x40000000U|((va+TA_STATE_PDS-p->pds_base)>>4);
 s[1]=0x02022200U|((p->state_bytes/16)<<26)|((p->state_words+3)/4);
 s[2]=0x81c00000U|a.index_count;
 s[3]=a.index_va;
 s[4]=w2;
 s[5]=0x003fffff;
 s[6]=w4|((va+TA_VERTEX_PDS-p->pds_base)>>4);
 s[7]=w5|(p->vertex_bytes/16);
 s[8]=0x40000000U|((va+TA_FLUSH_PDS-p->pds_base)>>4);
 s[9]=0xe100U|((p->flush_bytes/16)<<26);
 s[10]=0x60000000U|((va+TA_END_PDS-p->pds_base)>>4);
 s[11]=0x02022201U|((p->end_bytes/16)<<26);
 s[12]=0xc0000000U;
 /* SGXAddRenderTarget 10fb0..110f4: single sample, 4x4 macrotiles.
  * SGXKickTA f3ec..f4d8 => libsrv_init.so 922c..9264. */
 const uint32_t mx=triangle?1:16,my=triangle?1:12;
 a.te[0]=0;
 a.te[1]=0x80000000U|(mx<<22)|(2*mx<<12)|3*mx;
 a.te[2]=(my<<22)|(2*my<<12)|3*my;
 a.te[3]=((rows-1)<<12)|(cols-1);
 a.te[4]=mx*my;
 a.te[5]=0x400000;
 a.te[6]=a.stream_va;
 a.te[7]=0xa2;
 *out=a;
 return ta_links_ok(mem,a.first,a.pages);
}

/* Host-only binding record in the gap between the DPM descriptor and VDM.
 * Never consumed as a firmware command or a register list. */
#define TA_BINDINGS 0x10040U
struct ta_bindings {
 uint32_t request_base, table, descriptor, pool, pds, use0, use10, te[8];
};
_Static_assert(TA_DESCRIPTOR + 15*4 <= TA_BINDINGS &&
               TA_BINDINGS + sizeof(struct ta_bindings) <= TA_STREAM,
               "TA metadata overlap");
_Static_assert((TA_BINDINGS % _Alignof(struct ta_bindings)) == 0,
               "TA_BINDINGS alignment");

static void ta_stage_bindings(uint32_t *mem,const struct ta_packet *a,
                              const struct ta_program *p)
{
 uint32_t va=a->stream_va-TA_STREAM;
 struct ta_bindings b={a->base,va,va+TA_DESCRIPTOR,va+TA_POOL,
                       p->pds_base,va+TA_PIXEL_USE,va+TA_USE,{0}};
 memcpy(b.te,a->te,sizeof b.te);
 memcpy(mem+TA_BINDINGS/4,&b,sizeof b);
}

/* Resolve the fixed 64x64 fixture from a readback. Never dereference
 * addresses from the packet. Offsets below are relative to the GEM start. */
static const char *ta_check64(const uint32_t *mem,uint32_t bytes,uint32_t va,
                              uint32_t bo_bytes,struct ta_bindings *out)
{
 if(!mem||!out||bytes<TA_POOL||bo_bytes<TA_BYTES||(va&4095)||
    va<0x400000U||va>0x0f000000U-TA_BYTES)return "range";
 struct ta_bindings b;
 memcpy(&b,mem+TA_BINDINGS/4,sizeof b);
 if(b.request_base!=(va&0xff00000U)||b.table!=va||
    b.descriptor!=va+TA_DESCRIPTOR||b.pool!=va+TA_POOL||
    b.pds!=b.request_base||b.use0!=va+TA_PIXEL_USE||
    b.use10!=va+TA_USE)return "bindings";
 uint32_t first=(b.pool-b.request_base)>>12,last=first+TA_PAGES-1;
 const uint32_t *d=mem+TA_DESCRIPTOR/4,*s=mem+TA_STREAM/4;
 if(d[1]!=TA_PAGES||d[2]!=((last<<16)|first)||d[6]!=d[2]||
    d[3]!=((last-1)<<16)||d[7]!=d[3]||d[4]!=va||
    !ta_links_ok(mem,first,TA_PAGES))return "dpm";
 const uint32_t te[]={0,0x80402003,0x00402003,0x3003,1,0x400000,va+TA_STREAM,0xa2};
 if(memcmp(b.te,te,sizeof te))return "te";
 uint32_t ps=(va+TA_STATE_PDS-b.pds)>>4,pv=(va+TA_VERTEX_PDS-b.pds)>>4;
 uint32_t pf=(va+TA_FLUSH_PDS-b.pds)>>4,pe=(va+TA_END_PDS-b.pds)>>4;
 uint32_t px=(va+TA_PIXEL_PDS-b.pds)>>4;
 if(s[0]!=(0x40000000U|ps)||s[2]!=0x81c00003U||s[3]!=va+TA_INDICES||
    (s[6]&0xffffU)!=pv||s[8]!=(0x40000000U|pf)||
    s[10]!=(0x60000000U|pe)||s[12]!=0xc0000000U)return "vdm";
 const uint32_t *m=mem+TA_STATE_DATA/4;
 if(mem[TA_STATE_PDS/4]!=va+TA_STATE_DATA||mem[TA_VERTEX_PDS/4]!=va+TA_VERTICES||
    mem[TA_END_PDS/4+4]!=0x00030003U||m[5]!=0x80000003U||m[6]!=3||
    m[2]!=((3U<<26)|px)||m[4]!=((4U<<26)|(px+8)))return "pds-mte";
 const float xyzw[]={8,8,0.5f,1,56,8,0.5f,1,8,56,0.5f,1};
 float vtx[12];
 memcpy(vtx,mem+TA_VERTICES/4,sizeof vtx);
 if(mem[TA_INDICES/4]!=0x10002U||mem[TA_INDICES/4+1])return "geometry";
 for(unsigned i=0;i<12;i++)if(vtx[i]!=xyzw[i])return "geometry";
 *out=b;
 return NULL;
}
#endif
