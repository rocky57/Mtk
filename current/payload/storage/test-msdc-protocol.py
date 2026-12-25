#!/usr/bin/env python3
"""Execute real host functions with deterministic fake MMIO; no hardware claim.

Regressions: oldcard CMD0/CID/CMD7 reinit, late data CRC, truncated FIFO,
CMD7 controller response encoding, raw-vs-stock eMMC geometry and write bounds,
the first SD request failure captured before status clearing or recovery, and
the SD open-ended CMD18 STOP OUT_OF_RANGE exception without losing real errors.
"""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def function(source, name):
    match = re.search(r'(?m)^static[^\n;]*\b' + re.escape(name) + r'\s*\(', source)
    if not match:
        raise AssertionError(f'function definition missing: {name}')
    start = match.start()
    body = source.index('{', match.end())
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
#define dev_dbg(...) ((void)0)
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
#define ktime_add_us(a,b) ((a)+(b))
#define ktime_before(a,b) ((a)<(b))
#define __iomem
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
static u32 readl(void *p) {return fake_read((uintptr_t)p);}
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

# Compile the real SD command/request path, with deterministic hardware events.
# In particular, CMD18 data can succeed while the following CMD12 fails or
# reports the allowed open-ended-read OUT_OF_RANGE condition. Real errors must
# retain first-failure evidence, while the allowed status preserves data and
# qualification without resetting the host or lowering its clock.
SD_REQUEST_COMMON = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
typedef uint32_t u32;
typedef unsigned char u8;
#define BIT(n) (1U<<(n))
#define GENMASK(h,l) (((~0U)<<(l)) & ((~0U)>>(31-(h))))
#define MMC_SELECT_CARD 7U
#define MMC_STOP_TRANSMISSION 12U
#define MMC_SEND_STATUS 13U
#define MMC_READ_SINGLE_BLOCK 17U
#define MMC_READ_MULTIPLE_BLOCK 18U
#define MMC_WRITE_BLOCK 24U
#define MMC_RSP_PRESENT 1U
#define MMC_RSP_136 2U
#define MMC_RSP_CRC 4U
#define MMC_RSP_BUSY 8U
#define MMC_RSP_R1 (MMC_RSP_PRESENT|MMC_RSP_CRC)
#define MMC_RSP_R1B (MMC_RSP_R1|MMC_RSP_BUSY)
#define MMC_DATA_WRITE 1U
#define MMC_DATA_READ 2U
#define R1_STATUS(x) ((x)&0xFFF9A000U) /* Linux 5.19 include/linux/mmc/mmc.h */
#define R1_OUT_OF_RANGE BIT(31)
#define PD10_READ_BLOCKS 16U
#define CFG 0x00
#define PS 0x08
#define INT 0x0c
#define FIFO 0x14
#define CMD 0x34
#define ARG 0x38
#define STS 0x3c
#define RESP0 0x40
#define BLKNUM 0x50
#define CMDOK BIT(8)
#define CMDTO BIT(9)
#define CMDCRC BIT(10)
#define XFER BIT(12)
#define DATCRC BIT(15)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x,v) ((x)=(v))
#define smp_store_release(p,v) (*(p)=(v))
#define smp_load_acquire(p) (*(p))
#define mmc_dev(x) (x)
#define container_of(p,t,m) ((t *)((char *)(p)-offsetof(t,m)))
struct work_struct { int unused; };
struct scatterlist { void *buf; unsigned len; };
struct mmc_data { unsigned blocks,blksz,flags,sg_len,bytes_xfered; int error; struct scatterlist *sg; };
struct mmc_command { unsigned opcode,arg,flags,resp[4]; int error; };
struct mmc_request { struct mmc_command *cmd,*stop,*sbc; struct mmc_data *data; };
struct mmc_card { int present; };
struct mmc_host { struct mmc_card *card; unsigned actual_clock; };
enum {
 SC_STOP_OOR=13, SC_STOP_OOR_OTHER, SC_STOP_OOR_DATA_CRC,
 SC_STOP_OOR_SHORT, SC_STOP_OOR_CMD_CRC, SC_STOP_OOR_CMD_TIMEOUT,
 SC_STOP_OOR_CARD_BUSY, SC_STOP_OOR_CONTROLLER_BUSY, SC_STOP_OOR_LATE_BUSY
};
/* Actual pd10_sd_failure declaration is inserted here. */
'''

SD_REQUEST_STUBS = r'''
struct pd10_host {
 struct mmc_host *mmc;
 unsigned char *base;
 struct work_struct work;
 struct mmc_request *mrq;
 int ios_err;
 unsigned hz,init_attempt;
 unsigned long parent_hz;
 bool seen_response,multi_started,read_qualified,read_multi,sampled_falling;
 u32 stop_oor_ignored,stop_oor_last_resp;
 struct pd10_sd_failure first_failure;
 unsigned char buf[PD10_READ_BLOCKS*512];
};
static u32 regs[128];
static unsigned scenario,active_opcode,stop_sts_reads,resets,fallbacks,completed,sent,first_logs;
static bool clear_before_capture;
static bool oor_scenario(void) {
 return scenario>=SC_STOP_OOR && scenario<=SC_STOP_OOR_LATE_BUSY;
}
static unsigned long long ktime_get(void) { return 123456ULL; }
#define ktime_to_ms(x) (x)
static void fake_log(const char *fmt,...) __attribute__((format(printf,1,2)));
static void fake_log(const char *fmt,...) {
 if(!strncmp(fmt,"SD FIRST FAILURE",16))first_logs++;
}
#define dev_info(dev,...) ((void)(dev),fake_log(__VA_ARGS__))
#define dev_info_ratelimited(dev,...) ((void)(dev),fake_log(__VA_ARGS__))
#define dev_dbg(dev,...) ((void)(dev))
#define dev_warn(dev,...) ((void)(dev),fake_log(__VA_ARGS__))
#define dev_warn_ratelimited(dev,...) ((void)(dev),fake_log(__VA_ARGS__))
#define dev_err_ratelimited(dev,...) ((void)(dev),fake_log(__VA_ARGS__))
static int sysfs_emit_at(char *buf,int offset,const char *fmt,...) __attribute__((format(printf,3,4)));
static int sysfs_emit_at(char *buf,int offset,const char *fmt,...) {
 va_list ap;va_start(ap,fmt);int n=vsnprintf(buf+offset,4096U-offset,fmt,ap);va_end(ap);return n;
}
static u32 fake_read(uintptr_t reg) {
 if(reg==STS && active_opcode==12) {
  stop_sts_reads++;
  if(scenario==1 || scenario==SC_STOP_OOR_CONTROLLER_BUSY ||
     ((scenario==12 || scenario==SC_STOP_OOR_LATE_BUSY) && stop_sts_reads>=2))return BIT(0);
 }
 if(reg==PS && active_opcode==12 && (scenario==2 || scenario==SC_STOP_OOR_CARD_BUSY))return 0x01000001;
 return regs[reg/4];
}
static u32 rd(struct pd10_host *h,unsigned r) {(void)h;return fake_read(r);}
static u32 readl(void *p) {return fake_read((uintptr_t)p);}
static void wr(struct pd10_host *h,unsigned r,u32 v) {
 if(r==INT) {
  if((scenario==5 || scenario==8 || scenario==SC_STOP_OOR_CMD_CRC) && (v&CMDCRC) && !h->first_failure.phase)clear_before_capture=true;
  if((scenario==3 || scenario==6 || scenario==SC_STOP_OOR_OTHER) && (v&CMDOK) && R1_STATUS(regs[RESP0/4]) && !h->first_failure.phase)clear_before_capture=true;
  regs[INT/4]&=~v;return;
 }
 regs[r/4]=v;
 if(r==CMD) {
  active_opcode=v&63;sent++;regs[RESP0/4]=0x900;regs[INT/4]=CMDOK;
  if((scenario==5 && active_opcode==18)||(scenario==8 && active_opcode==17))regs[INT/4]=CMDCRC;
  if(scenario==11 && active_opcode==18)regs[INT/4]=0;
  if(scenario==3 && active_opcode==12)regs[RESP0/4]=BIT(22)|0x900;
  if(scenario==6 && active_opcode==18)regs[RESP0/4]=BIT(31)|0x900;
  if(oor_scenario() && active_opcode==12) {
   regs[RESP0/4]=0x80000b00;
   if(scenario==SC_STOP_OOR_OTHER)regs[RESP0/4]|=BIT(22);
   if(scenario==SC_STOP_OOR_CMD_CRC)regs[INT/4]=CMDCRC;
   if(scenario==SC_STOP_OOR_CMD_TIMEOUT)regs[INT/4]=0;
  }
 }
}
#define readl_poll_timeout(addr,value,condition,delay,timeout) \
 ({ (void)(delay);(void)(timeout);(value)=fake_read((uintptr_t)(addr));(condition)?0:-ETIMEDOUT; })
static int recover_host(struct pd10_host *h) {
 assert(h->first_failure.phase); /* before reset, never after it */
 resets++;memset(regs,0,sizeof(regs));regs[PS/4]=BIT(16);active_opcode=0;return 0;
}
static int fifo_clear(struct pd10_host *h) {(void)h;return 0;}
static int init_profile(struct pd10_host *h) {(void)h;return 0;}
static bool write_card_allowed(struct pd10_host *h) {(void)h;return false;}
static unsigned sg_copy_to_buffer(struct scatterlist *sg,unsigned count,void *buf,unsigned n) {
 assert(count==1&&sg->len>=n);memcpy(buf,sg->buf,n);return n;
}
static unsigned sg_copy_from_buffer(struct scatterlist *sg,unsigned count,void *buf,unsigned n) {
 assert(count==1&&sg->len>=n);memcpy(sg->buf,buf,n);return n;
}
static int pio_transfer(struct pd10_host *h,struct mmc_data *d) {
 if(scenario==4 || scenario==9 || scenario==SC_STOP_OOR_DATA_CRC){regs[INT/4]=XFER|DATCRC;return -EILSEQ;}
 if(scenario==SC_STOP_OOR_SHORT){regs[INT/4]=XFER;return -EIO;}
 memset(h->buf,0x5a,d->blksz*d->blocks);regs[INT/4]=XFER;return 0;
}
static int pd10_data_clock(struct pd10_host *h,struct mmc_data *d) {(void)h;(void)d;return 0;}
static void pd10_downgrade(struct pd10_host *h) {
 assert(h->first_failure.phase); /* evidence precedes fallback too */
 fallbacks++;h->read_multi=false;h->mmc->actual_clock=985000;
}
static void pd10_qualify_reads(struct pd10_host *h,struct mmc_command *c,struct mmc_data *d) {(void)h;(void)c;(void)d;}
static void mmc_request_done(struct mmc_host *h,struct mmc_request *m) {(void)h;(void)m;completed++;}
'''

SD_REQUEST_TEST = r'''
static void stop_status_policy_test(void) {
 struct mmc_command cmd={.opcode=18},stop={.opcode=12,.resp={0x80000b00}},sbc={.opcode=23};
 struct mmc_data data={.blocks=8,.blksz=512,.flags=MMC_DATA_READ,.bytes_xfered=4096};
 struct mmc_request req={.cmd=&cmd,.stop=&stop,.data=&data};
 struct pd10_host h={.mrq=&req};
 assert(pd10_stop_error_bits(&h,&stop)==0 && stop.resp[0]==0x80000b00);
 /* Each disqualifying context must retain the original OUT_OF_RANGE.
  * Full request tests below also exercise CRC/short-data/timeout paths. */
 for(unsigned variant=0;variant<18;variant++) {
  struct mmc_command c=cmd,s=stop,other=stop;
  struct mmc_data d=data;
  struct mmc_request r={.cmd=&c,.stop=&s,.data=&d};
  h.mrq=&r;
  switch(variant) {
  case 0:h.mrq=NULL;break;
  case 1:r.stop=&other;break;
  case 2:s.opcode=13;break;
  case 3:s.arg=1;break;
  case 4:r.cmd=NULL;break;
  case 5:c.opcode=17;break;
  case 6:c.opcode=25;break;
  case 7:r.sbc=&sbc;break;
  case 8:c.error=-EIO;break;
  case 9:r.data=NULL;break;
  case 10:d.error=-EILSEQ;break;
  case 11:d.flags=MMC_DATA_WRITE;break;
  case 12:d.flags=MMC_DATA_READ|MMC_DATA_WRITE;break;
  case 13:d.blksz=256;break;
  case 14:d.blocks=1;d.bytes_xfered=512;break;
  case 15:d.blocks=17;d.bytes_xfered=8704;break;
  case 16:d.bytes_xfered=3584;break;
  case 17:d.bytes_xfered=4608;break;
  }
  assert(pd10_stop_error_bits(&h,&s)==R1_OUT_OF_RANGE);
  assert(s.resp[0]==0x80000b00);
 }
 h.mrq=&req;
 for(unsigned bit=0;bit<31;bit++) {
  stop.resp[0]=0x80000b00|BIT(bit);
  assert(pd10_stop_error_bits(&h,&stop)==R1_STATUS(BIT(bit)));
 }
 puts("PASS: STOP exception requires associated CMD18/no CMD23/read/full bytes; all other R1 error bits retained; raw response unchanged");
}
static void request_test(void) {
 unsigned char buffer[8192];char text[4096];
 struct scatterlist sg={.buf=buffer,.len=sizeof(buffer)};
 struct mmc_card card={.present=1};struct mmc_host mmc={.card=&card};
 for(scenario=0;scenario<=SC_STOP_OOR_LATE_BUSY;scenario++) {
  if(scenario==10)continue;
  bool single=scenario==8||scenario==9;
  struct mmc_command cmd={.opcode=single?17:18,.arg=scenario==SC_STOP_OOR?0x00e6bff0:1234,.flags=MMC_RSP_R1};
  struct mmc_command stop={.opcode=12,.flags=MMC_RSP_R1B};
  struct mmc_data data={.blocks=single?1:oor_scenario()?8:16,.blksz=512,.flags=MMC_DATA_READ,.sg=&sg,.sg_len=1};
  struct mmc_request req={.cmd=&cmd,.stop=single?NULL:&stop,.data=&data};
  struct pd10_host h={.mmc=&mmc,.hz=12000000,.read_qualified=true,.read_multi=true,.mrq=&req};
  memset(regs,0,sizeof(regs));regs[CFG/4]=0x59b;regs[PS/4]=0x010f8001;regs[FIFO/4]=0x20;
  if(scenario==7)regs[STS/4]=3;
  mmc.actual_clock=9850000;active_opcode=0;stop_sts_reads=0;resets=0;fallbacks=0;completed=0;sent=0;first_logs=0;clear_before_capture=false;
  pd10_work(&h.work);
  assert(completed==1 && h.mrq==NULL && !clear_before_capture);
  if(scenario==0 || scenario==SC_STOP_OOR) {
   assert(!h.first_failure.phase && !resets && !fallbacks && data.bytes_xfered==data.blocks*512U);
   assert(!cmd.error && !data.error && !stop.error && h.read_multi && h.read_qualified && mmc.actual_clock==9850000);
   pd10_failure_status(&h,text,0);assert(!strcmp(text,"SD_FIRST_FAILURE=none\n"));
   if(scenario==SC_STOP_OOR) {
    assert(stop.resp[0]==0x80000b00 && h.stop_oor_ignored==1 && h.stop_oor_last_resp==0x80000b00);
    for(unsigned i=0;i<4096;i++)assert(buffer[i]==0x5a);
    h.mrq=&req;pd10_work(&h.work);
    assert(completed==2 && !h.first_failure.phase && !resets && !fallbacks && data.bytes_xfered==4096);
    assert(h.stop_oor_ignored==2 && h.stop_oor_last_resp==0x80000b00 && stop.resp[0]==0x80000b00);
    assert(h.read_multi && mmc.actual_clock==9850000);
   }else assert(!h.stop_oor_ignored && !h.stop_oor_last_resp);
   continue;
  }
  assert(!h.stop_oor_ignored && !h.stop_oor_last_resp);
  const struct pd10_sd_failure *f=&h.first_failure;
  assert(f->phase && first_logs==1 && f->opcode==cmd.opcode && f->arg==1234);
  assert(f->clock==9850000 && f->cfg==0x59b && f->uptime_ms==123456);
  assert(!f->write && !f->internal && f->blocks==data.blocks && f->blksz==512);
  if(scenario==7) {
   assert(!strcmp(f->phase,"pre-command-busy") && f->sts==3 && f->cmd_error==-ETIMEDOUT);
   assert(!cmd.error && !data.error && !stop.error && resets==1 && !fallbacks && data.bytes_xfered==8192);
  }else{
   assert(resets>=1 && fallbacks==1 && !h.read_multi && data.bytes_xfered==0 && mmc.actual_clock==985000);
  }
  if(scenario==1 || scenario==2 || scenario==3 || scenario==12 || scenario==SC_STOP_OOR_OTHER ||
     scenario>=SC_STOP_OOR_CMD_CRC) {
   assert(!f->cmd_error && !f->data_error && f->stop_error==stop.error && f->failed_opcode==12);
   assert(f->bytes==data.blocks*512U && f->failed_arg==0);
   if(scenario==1)assert(!strcmp(f->phase,"r1b-controller-busy")&&f->sts==1&&stop.error==-ETIMEDOUT);
   if(scenario==2)assert(!strcmp(f->phase,"r1b-card-busy")&&!(f->ps&BIT(16))&&stop.error==-ETIMEDOUT);
   if(scenario==3)assert(!strcmp(f->phase,"stop-status")&&f->stop_response==(BIT(22)|0x900)&&f->int_status==CMDOK&&stop.error==-EIO);
   if(scenario==12)assert(!strcmp(f->phase,"stop-controller-busy")&&f->sts==1&&stop.error==-ETIMEDOUT);
   if(scenario==SC_STOP_OOR_OTHER)assert(!strcmp(f->phase,"stop-status")&&f->stop_response==(0x80000b00|BIT(22))&&f->int_status==CMDOK&&stop.error==-EIO);
   if(scenario==SC_STOP_OOR_CMD_CRC)assert(!strcmp(f->phase,"command-response")&&f->int_status==CMDCRC&&stop.error==-EILSEQ);
   if(scenario==SC_STOP_OOR_CMD_TIMEOUT)assert(!strcmp(f->phase,"command-response")&&!f->int_status&&stop.error==-ETIMEDOUT);
   if(scenario==SC_STOP_OOR_CARD_BUSY)assert(!strcmp(f->phase,"r1b-card-busy")&&f->stop_response==0x80000b00&&!(f->ps&BIT(16))&&stop.error==-ETIMEDOUT);
   if(scenario==SC_STOP_OOR_CONTROLLER_BUSY)assert(!strcmp(f->phase,"r1b-controller-busy")&&f->stop_response==0x80000b00&&f->sts==1&&stop.error==-ETIMEDOUT);
   if(scenario==SC_STOP_OOR_LATE_BUSY)assert(!strcmp(f->phase,"stop-controller-busy")&&f->stop_response==0x80000b00&&f->sts==1&&stop.error==-ETIMEDOUT);
  }
  if(scenario==4 || scenario==9 || scenario==SC_STOP_OOR_DATA_CRC)assert(!strcmp(f->phase,"pio-data")&&!f->cmd_error&&f->data_error==-EILSEQ&&f->int_status==(XFER|DATCRC));
  if(scenario==SC_STOP_OOR_SHORT)assert(!strcmp(f->phase,"pio-data")&&!f->cmd_error&&f->data_error==-EIO&&f->int_status==XFER);
  if(scenario==5 || scenario==8)assert(!strcmp(f->phase,"command-response")&&f->cmd_error==-EILSEQ&&f->int_status==CMDCRC);
  if(scenario==6)assert(!strcmp(f->phase,"command-status")&&f->cmd_error==-EIO&&f->response==(BIT(31)|0x900)&&f->int_status==CMDOK);
  if(scenario==11)assert(!strcmp(f->phase,"command-response")&&f->cmd_error==-ETIMEDOUT&&!f->int_status);
  /* A later different error cannot replace first-failure evidence. */
  struct pd10_sd_failure saved=*f;h.mrq=&req;
  pd10_record_failure(&h,&cmd,"later",-ERANGE);
  assert(!memcmp(&saved,f,sizeof(saved)) && first_logs==1);
  memset(text,0,sizeof(text));memcpy(text,"prefix\n",7);int n=pd10_failure_status(&h,text,7);
  assert(n>0 && !strncmp(text,"prefix\nSD_FIRST_FAILURE ",24));
  assert(strstr(text,"clock=9850000 ") && strstr(text,"cmd_err=") && strstr(text,"data_err=") && strstr(text,"stop_err="));
 }
 puts("PASS: real SD exec/request functions: physical 80000b00 STOP after 4096 bytes preserves data/clock/CMD18 and increments counter; mixed R1/CRC/short/timeout/busy errors still fail before W1C/reset/fallback");
}
int main(void) { stop_status_policy_test();request_test();return 0; }
'''

with tempfile.TemporaryDirectory() as td:
    tmp = Path(td)
    for driver in ('pd10-msdc-pio.c', 'pd10-extra-mmc.c'):
        source = (ROOT / 'module' / driver).read_text()
        unit = COMMON + function(source, 'response_type')
        if driver == 'pd10-extra-mmc.c':
            unit += function(source, 'pd10_poll_fast')
        unit += function(source, 'pio_transfer')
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

    source = (ROOT / 'module' / 'pd10-msdc-pio.c').read_text()
    failure_struct = source[source.index('struct pd10_sd_failure {'):]
    failure_struct = failure_struct[:failure_struct.index('};')+2]
    unit = SD_REQUEST_COMMON + failure_struct + SD_REQUEST_STUBS
    for name in ('pd10_record_failure', 'pd10_failure_status', 'response_type', 'pd10_stop_error_bits', 'exec_cmd', 'pd10_work'):
        unit += function(source, name)
    unit += SD_REQUEST_TEST
    path = tmp / 'sd-request.c'
    path.write_text(unit)
    exe = path.with_suffix('')
    subprocess.run(['cc', '-std=gnu99', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-Wno-unused-function', '-Wno-misleading-indentation',
                    str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

print('PASS: host execution only; no claim of ARM build or hardware qualification')
