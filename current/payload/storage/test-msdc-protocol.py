#!/usr/bin/env python3
"""Execute real host functions with deterministic fake MMIO; no hardware claim.

Regressions: oldcard CMD0/CID/CMD7 reinit, late data CRC, truncated FIFO,
CMD7 controller response encoding, raw-vs-stock eMMC geometry and write bounds.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def function(source, name):
    start = source.index('static ', source.index(name + '(') - 25)
    body = source.index('{', source.index(name + '(', start))
    depth = 1
    end = body + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


COMMON = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "pd10-emmc-layout.h"
typedef uint32_t u32;
typedef unsigned char u8;
typedef unsigned long ktime_t;
#define BIT(n) (1U<<(n))
#define MMC_SELECT_CARD 7
#define MMC_SEND_EXT_CSD 8
#define MMC_RSP_PRESENT 1U
#define MMC_RSP_136 2U
#define MMC_RSP_CRC 4U
#define MMC_RSP_BUSY 8U
#define MMC_RSP_R1 (MMC_RSP_PRESENT|MMC_RSP_CRC)
#define MMC_CMD_ADTC 32U
#define MMC_DATA_WRITE 1U
#define MMC_DATA_READ 2U
#define PD10_SAFE_HZ 1000000U
#define INT 0x0c
#define FIFO 0x14
#define RX 0x1c
#define TX 0x18
#define STS 0x3c
#define PS 0x08
#define XFER BIT(12)
#define DATTO BIT(14)
#define DATCRC BIT(15)
#define FIFO_BYTES 128U
#define mmc_dev(x) (x)
#define dev_info_ratelimited(...) ((void)0)
#define dev_info(...) ((void)0)
#define dev_err(...) ((void)0)
#define mutex_lock(x) ((void)(x))
#define mutex_unlock(x) ((void)(x))
#define min(a,b) ((a)<(b)?(a):(b))
#define cond_resched() ((void)0)
#define udelay(x) ((void)(x))
#define usleep_range(a,b) ((void)(a),(void)(b))
struct scatterlist { void *buf; unsigned len; };
struct mmc_data { unsigned blksz,blocks,flags,timeout_ns,bytes_xfered,sg_len; int error; struct scatterlist *sg; };
struct mmc_command { unsigned opcode,arg,flags,resp[4]; int error; };
struct mmc_card { struct { unsigned rev,sectors; } ext_csd; unsigned raw_cid[4]; };
struct mmc_host { struct mmc_card *card; };
struct pd10_host {
 struct mmc_host *mmc;
 unsigned char *base;
 bool sdio,ext_seen,reinit_cid_ok,cache_active;
 int layout_lock;
 unsigned hz,layout_generation,ext_refreshes;
 u8 part_config,probe_buf[512],buf[16384];
 struct pd10_emmc_layout layout;
};
static unsigned long clock_tick;
static ktime_t ktime_get(void) { return ++clock_tick; }
#define ktime_add_ms(a,b) ((a)+(b))
#define ktime_before(a,b) ((a)<(b))
static unsigned mode,consumed,total,idle_seen;
static u32 fake_read(uintptr_t reg) {
 if(reg==INT) {
  if(mode==3)return DATTO;
  if((mode==1 && consumed==total)||(mode==4 && idle_seen))return XFER|DATCRC;
  return XFER;
 }
 if(reg==FIFO)return mode==2?0:total-consumed;
 if(reg==RX) { consumed+=4;return 0x5a5a5a5a; }
 if(reg==STS)idle_seen=1;
 if(reg==PS)return BIT(16);
 return 0;
}
static u32 rd(struct pd10_host *h,unsigned r) {(void)h;return fake_read(r);}
static void wr(struct pd10_host *h,unsigned r,u32 v) {(void)h;(void)v;if(r==TX)consumed+=4;}
static u8 readb(void *p) {(void)p;consumed++;return 0x5a;}
static void writeb(u8 v,void *p) {(void)p;(void)v;consumed++;}
#define readl_poll_timeout(addr,value,condition,delay,timeout) \
 ({ (void)(delay);(void)(timeout);(value)=fake_read((uintptr_t)(addr));(condition)?0:-ETIMEDOUT; })
static void sg_init_one(struct scatterlist *sg,void *buf,unsigned n) {sg->buf=buf;sg->len=n;}
static unsigned calls,refresh_mode;
static u8 ext_fixture[512];
static int exec_cmd(struct pd10_host *h,struct mmc_command *cmd,struct mmc_data *d) {
 calls++;
 assert(cmd->opcode==8 && cmd->arg==0 && cmd->flags==(MMC_RSP_R1|MMC_CMD_ADTC));
 assert(d && d->blksz==512 && d->blocks==1 && d->flags==MMC_DATA_READ);
 assert(d->sg_len==1 && d->sg->len==512 && d->timeout_ns);
 if(refresh_mode==1)return -ETIMEDOUT;
 if(refresh_mode==2){d->error=-EILSEQ;return 0;}
 memcpy(d->sg->buf,ext_fixture,512);
 pd10_emmc_decode_layout(ext_fixture,&h->layout);
 h->ext_seen=true;h->part_config=ext_fixture[179];h->cache_active=ext_fixture[33];h->layout_generation++;
 d->bytes_xfered=refresh_mode==3?256:512;
 return 0;
}
static void fixture(void) {
 unsigned cap=7634944;
 memset(ext_fixture,0,sizeof(ext_fixture));
 ext_fixture[192]=5;ext_fixture[226]=8;
 for(unsigned i=0;i<4;i++)ext_fixture[212+i]=cap>>(i*8);
}
'''

GEOMETRY_TEST = r'''
static void geometry_test(void) {
 struct pd10_emmc_layout map;
 fixture();pd10_emmc_decode_layout(ext_fixture,&map);
 assert(map.valid && map.mbr_lba==8192 && map.boot_bytes==1048576 && map.raw_sectors==7634944);
 assert((uint64_t)(map.mbr_lba+96032)*512==0x032e4000);
 ext_fixture[168]=1;pd10_emmc_decode_layout(ext_fixture,&map);
 assert(map.valid && map.mbr_lba==7936);
 assert((uint64_t)(map.mbr_lba+96032)*512==0x032c4000);
 for(unsigned i=143;i<155;i++) {
  fixture();ext_fixture[i]=1;pd10_emmc_decode_layout(ext_fixture,&map);
  assert(!map.valid && map.mbr_lba==PD10_MBR_UNKNOWN);
 }
 fixture();ext_fixture[226]=255;pd10_emmc_decode_layout(ext_fixture,&map);assert(!map.valid);
 fixture();ext_fixture[226]=0;pd10_emmc_decode_layout(ext_fixture,&map);assert(!map.valid);
 fixture();ext_fixture[192]=255;pd10_emmc_decode_layout(ext_fixture,&map);assert(!map.valid);
 fixture();ext_fixture[212]^=1;pd10_emmc_decode_layout(ext_fixture,&map);assert(!map.valid);
 fixture();ext_fixture[179]=1;pd10_emmc_decode_layout(ext_fixture,&map);assert(!map.valid && map.user_partition==1);
 fixture();ext_fixture[179]=0x40;pd10_emmc_decode_layout(ext_fixture,&map);assert(map.valid && map.user_partition==0);
 fixture();
 puts("PASS: real EXT_CSD layout decoder, three address spaces, RPMB, bad revision/capacity/GP/partition rejection");
}
'''

PIO_TEST = r'''
static void pio_test(void) {
 struct pd10_host h={.hz=1000000};
 struct mmc_data d={.blocks=1,.blksz=16,.flags=MMC_DATA_READ};
 for(unsigned sdio=0;sdio<2;sdio++) {
  h.sdio=sdio;
  mode=0;consumed=0;total=16;clock_tick=0;
  assert(pio_transfer(&h,&d)==0 && consumed==16);
  for(unsigned i=0;i<16;i++)assert(h.buf[i]==0x5a);
  mode=1;consumed=0;clock_tick=0;
  assert(pio_transfer(&h,&d)==-EILSEQ && consumed==16);
  mode=2;consumed=0;clock_tick=0;
  assert(pio_transfer(&h,&d)==-EIO && consumed==0);
  mode=3;consumed=0;clock_tick=0;
  assert(pio_transfer(&h,&d)==-ETIMEDOUT && consumed==0);
  mode=4;consumed=0;clock_tick=0;idle_seen=0;
  assert(pio_transfer(&h,&d)==-EILSEQ && consumed==16 && idle_seen);
 }
 mode=0;consumed=0;total=3;clock_tick=0;d.blksz=3;
 assert(pio_transfer(&h,&d)==0 && consumed==3);
 struct mmc_command c={.opcode=7,.arg=1,.flags=MMC_RSP_R1};
 assert(response_type(&c)==7);c.arg=0;assert(response_type(&c)==0);
 c.opcode=17;assert(response_type(&c)==1);c.flags=MMC_RSP_PRESENT;assert(response_type(&c)==3);
 c.flags=MMC_RSP_PRESENT|MMC_RSP_136;assert(response_type(&c)==2);
 puts("PASS: actual host PIO function: good read, CRC after FIFO/idle, short FIFO, timeout, odd tail and CMD7 R1B");
}
'''

RESELECT_TEST = r'''
static void reselect_test(void) {
 struct mmc_card card={.ext_csd={.rev=5,.sectors=7634944}};
 struct mmc_host mmc={.card=&card};
 struct pd10_host h={.mmc=&mmc,.ext_seen=true,.layout={.valid=1,.mbr_lba=8192}};
 struct mmc_command select={.opcode=7,.arg=0x10000,.flags=MMC_RSP_R1};
 fixture();pd10_invalidate_ext_csd(&h);
 assert(!h.ext_seen && !h.layout.valid && h.cache_active && h.layout.mbr_lba==PD10_MBR_UNKNOWN);
 calls=0;assert(pd10_reselect_ext_csd(&h,&select)==-ENODEV && calls==0);
 h.reinit_cid_ok=true;refresh_mode=0;
 assert(pd10_reselect_ext_csd(&h,&select)==0 && calls==1 && h.ext_seen && h.layout.valid && h.ext_refreshes==1);
 assert(select.opcode==7 && select.arg==0x10000 && !select.error);
 assert(pd10_reselect_ext_csd(&h,&select)==0 && calls==1);
 for(refresh_mode=1;refresh_mode<=3;refresh_mode++) {
  pd10_invalidate_ext_csd(&h);h.reinit_cid_ok=true;
  assert(pd10_reselect_ext_csd(&h,&select)<0);
  assert(!h.ext_seen && !h.layout.valid && h.layout.mbr_lba==PD10_MBR_UNKNOWN);
 }
 refresh_mode=0;pd10_invalidate_ext_csd(&h);h.reinit_cid_ok=true;card.ext_csd.sectors--;
 assert(pd10_reselect_ext_csd(&h,&select)==-EIO && !h.ext_seen);card.ext_csd.sectors++;
 unsigned before=calls;
 h.sdio=true;assert(pd10_reselect_ext_csd(&h,&select)==0 && calls==before);
 h.sdio=false;mmc.card=NULL;assert(pd10_reselect_ext_csd(&h,&select)==0 && calls==before);mmc.card=&card;
 select.arg=0;assert(pd10_reselect_ext_csd(&h,&select)==0 && calls==before);
 select.arg=0x10000;select.opcode=13;assert(pd10_reselect_ext_csd(&h,&select)==0 && calls==before);
 puts("PASS: actual oldcard reselect helper: CMD0 invalidation, CID guard, fresh CMD8, cached bypass, no writes, failed/short/changed-capacity rejection");
}
'''

with tempfile.TemporaryDirectory() as td:
    tmp = Path(td)
    for driver in ('pd10-msdc-pio.c', 'pd10-extra-mmc.c'):
        source = (ROOT / 'module' / driver).read_text()
        unit = COMMON + function(source, 'response_type') + function(source, 'pio_transfer')
        unit += GEOMETRY_TEST + PIO_TEST
        if driver == 'pd10-extra-mmc.c':
            unit += function(source, 'pd10_invalidate_ext_csd')
            unit += function(source, 'pd10_reselect_ext_csd') + RESELECT_TEST
        unit += '\nint main(void){ geometry_test(); pio_test();'
        if driver == 'pd10-extra-mmc.c':
            unit += ' reselect_test();'
        unit += ' return 0; }\n'
        path = tmp / driver
        path.write_text(unit)
        exe = path.with_suffix('')
        subprocess.run(['cc', '-std=gnu99', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-function', '-Wno-unused-variable', '-Wno-misleading-indentation',
                        '-I', str(ROOT/'module'), str(path), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

print('PASS: host execution only; no claim of ARM build or hardware qualification')
