/* Actual MSDC implementation; only external QEMU plumbing uses a host shim. */
#include "../overlay/hw/arm/pd10-msdc.c"

static void pattern(uint8_t *p,unsigned lba,unsigned bytes)
{ for(unsigned i=0;i<bytes;i++) p[i]=(i%512+lba+i/512)&255; }
static void open_model(PD10MSDCState *s,BlockBackend *b,bool emmc,bool rw,const char *fault)
{
    uint8_t p[8192]; Error *error=NULL;
    memset(s,0,sizeof(*s)); memset(b,0,sizeof(*b)); now=0;
    b->file=tmpfile(); assert(b->file); b->writable=rw;
    b->length=emmc ? (int64_t)EMMC_SECTORS*512 : 67108864;
    assert(!ftruncate(fileno(b->file),b->length));
    pattern(p,0,512); assert(fwrite(p,1,512,b->file)==512);
    pattern(p,7936,sizeof(p)); assert(!fseeko(b->file,7936*512,SEEK_SET));
    assert(fwrite(p,1,sizeof(p),b->file)==sizeof(p)); assert(!fflush(b->file));
    pd10_msdc_init((Object*)s); s->blk=b; s->emmc=emmc; s->fault=(char*)fault;
    pd10_msdc_realize((DeviceState*)s,&error);
    if(error) { fprintf(stderr,"realize: %s\n",error->message); abort(); }
}
static void close_model(PD10MSDCState *s,BlockBackend *b)
{ pd10_msdc_finalize((Object*)s); free(s->irq); assert(!fclose(b->file)); }
static uint32_t rd(PD10MSDCState *s,unsigned off) { return pd10_msdc_read(s,off,4); }
static void wr(PD10MSDCState *s,unsigned off,uint32_t v) { pd10_msdc_write(s,off,v,4); }
static uint32_t cmd(PD10MSDCState *s,unsigned op,uint32_t arg,unsigned resp,unsigned blocks,bool write)
{
    wr(s,INT,~0u); wr(s,ARG,arg); wr(s,BLKNUM,blocks?blocks:1);
    uint32_t raw=op|(resp<<7);
    if(blocks) raw|=(blocks>1?1u<<12:1u<<11)|(512u<<16)|(write?1u<<13:0);
    if(op==12) raw|=1u<<14;
    wr(s,CMD,raw); step(1000000); return rd(s,INT);
}
static void setup(PD10MSDCState *s)
{
    wr(s,CFG,CFG_MODE|CFG_RST|CFG_PIO); assert(rd(s,CFG)&CFG_RST); step(1000);
    assert(!(rd(s,CFG)&CFG_RST)); wr(s,CFG,CFG_MODE|CFG_CKPDN|CFG_PIO|(123u<<8)); step(1000);
    assert(rd(s,CFG)&CFG_CKSTB);
    assert(cmd(s,0,0,0,0,false)&INT_CMDRDY);
    if(s->emmc) assert(cmd(s,1,0x40ff8000,3,0,false)&INT_CMDRDY);
    else {
        assert(cmd(s,8,0x1aa,1,0,false)&INT_CMDRDY); assert(rd(s,RESP0)==0x1aa);
        assert(cmd(s,55,0,1,0,false)&INT_CMDRDY); assert(cmd(s,41,0x40ff8000,3,0,false)&INT_CMDRDY);
    }
    assert(rd(s,RESP0)&(1u<<31)); assert(cmd(s,2,0,2,0,false)&INT_CMDRDY);
    assert(cmd(s,3,s->emmc?0x10000:0,1,0,false)&INT_CMDRDY);
    assert(cmd(s,9,0x10000,2,0,false)&INT_CMDRDY);
    assert(cmd(s,7,0x10000,7,0,false)&INT_CMDRDY);
    assert(cmd(s,13,0x10000,1,0,false)&INT_CMDRDY); assert(((rd(s,RESP0)>>9)&15)==CARD_TRAN);
}
static unsigned drain(PD10MSDCState *s,uint8_t *p,unsigned limit,unsigned access)
{
    unsigned got=0,budget=limit+20;
    while(budget--) {
        unsigned n=rd(s,FIFOCS)&255; assert(n<=128);
        if(!n) {
            if(rd(s,INT)&(INT_XFER|INT_DATTO|INT_DATCRC)) break;
            step(1000); continue;
        }
        while(n && got<limit) {
            unsigned width=MIN(access,MIN(n,limit-got));
            uint32_t v=pd10_msdc_read(s,RXDATA,width);
            for(unsigned k=0;k<width;k++) p[got++]=v>>(8*k);
            n-=width;
        }
        if(got==limit) break;
    }
    assert(budget); return got;
}
static void good_reads(bool emmc)
{
    PD10MSDCState s; BlockBackend b; uint8_t p[8192],expected[8192];
    open_model(&s,&b,emmc,false,"none"); setup(&s);
    for(unsigned access=1;access<=4;access*=2) {
        assert(cmd(&s,17,7937,1,1,false)&INT_CMDRDY);
        assert(drain(&s,p,512,access)==512); pattern(expected,7937,512);
        assert(!memcmp(p,expected,512)); assert(rd(&s,INT)&INT_XFER);
        assert(!(rd(&s,INT)&(INT_DATCRC|INT_DATTO)));
        assert(!(rd(&s,STS)&1));
    }
    assert(cmd(&s,18,7936,1,16,false)&INT_CMDRDY);
    assert(drain(&s,p,8192,4)==8192); pattern(expected,7936,8192); assert(!memcmp(p,expected,8192));
    assert(rd(&s,STS)&1); assert(cmd(&s,12,0,7,0,false)&INT_CMDRDY);
    assert(!(rd(&s,STS)&1)); assert(rd(&s,PS)&(1u<<16));
    if(emmc) {
        assert(cmd(&s,8,0,1,1,false)&INT_CMDRDY); assert(drain(&s,p,512,4)==512);
        assert(p[192]==5 && p[226]==8 && p[168]==1 && p[179]==0);
        assert(((uint32_t)p[212]|(uint32_t)p[213]<<8|(uint32_t)p[214]<<16|(uint32_t)p[215]<<24)==EMMC_SECTORS);
    }
    close_model(&s,&b); puts(emmc?"PASS eMMC PIO widths/multiblock/profile":"PASS SD PIO widths/multiblock/explicit STOP");
}
static void errors_and_irq(void)
{
    PD10MSDCState s; BlockBackend b; uint8_t p[512];
    open_model(&s,&b,false,false,"none"); setup(&s);
    wr(&s,INTEN,INT_CMDRDY|INT_XFER); assert(*s.irq==1);
    wr(&s,INT,~0u); assert(*s.irq==0);
    assert(cmd(&s,17,0,1,1,false)&INT_CMDRDY); assert(*s.irq==1);
    wr(&s,INT,INT_CMDRDY); assert(*s.irq==0); assert(drain(&s,p,512,4)==512); assert(*s.irq==1);
    wr(&s,INT,INT_CMDRDY); assert(rd(&s,INT)&INT_XFER); wr(&s,INT,INT_XFER); assert(*s.irq==0);
    assert(cmd(&s,17,b.length/512,1,1,false)&INT_CMDRDY); assert(rd(&s,RESP0)&R1_RANGE); assert(!(rd(&s,INT)&INT_XFER));
    assert(cmd(&s,24,0,1,1,true)&INT_CMDRDY); assert(rd(&s,RESP0)&R1_WP); assert(!(rd(&s,INT)&INT_XFER));
    b.fail_read=true; assert(cmd(&s,17,0,1,1,false)&INT_DATTO); assert(!(rd(&s,INT)&INT_XFER));
    b.fail_read=false; cmd(&s,13,0x10000,1,0,false); /* consume sticky card error */
    wr(&s,INT,~0u); wr(&s,DMA_CTRL,1); assert(rd(&s,INT)&INT_DATTO); assert(!(rd(&s,INT)&INT_XFER));
    assert(!(rd(&s,DMA_CFG)&1));
    close_model(&s,&b); puts("PASS W1C/IRQ, bounds, write protection, backend I/O error, unsupported DMA");
}
static void faults(void)
{
    const char *names[]={"cmd-timeout","read-crc","short-read","cmd12-busy"};
    for(unsigned i=0;i<ARRAY_SIZE(names);i++) {
        PD10MSDCState s; BlockBackend b; uint8_t p[1024];
        open_model(&s,&b,false,false,names[i]); setup(&s);
        uint32_t st=cmd(&s,i==3?18:17,7936,1,i==3?2:1,false);
        if(i==0) assert((st&INT_CMDTMO)&&!(st&(INT_CMDRDY|INT_XFER)));
        else {
            assert(st&INT_CMDRDY); unsigned got=drain(&s,p,i==3?1024:512,4);
            if(i==1) assert(got==512 && (rd(&s,INT)&INT_DATCRC));
            else if(i==2) assert(got==256 && (rd(&s,INT)&INT_XFER));
            else {
                assert(got==1024); assert(cmd(&s,12,0,7,0,false)&INT_CMDRDY);
                step(2000000000); assert((rd(&s,STS)&1)&&!(rd(&s,PS)&(1u<<16)));
                wr(&s,CFG,rd(&s,CFG)|CFG_RST); step(1000); assert(!(rd(&s,PS)&(1u<<16)));
                assert(cmd(&s,0,0,0,0,false)&INT_CMDRDY); assert(!(rd(&s,STS)&1));
            }
        }
        assert(s.fault_used);
        /* Controller reset and CMD0 must not accidentally re-arm one-shot faults. */
        wr(&s,CFG,rd(&s,CFG)|CFG_RST); step(1000); assert(s.fault_used);
        assert(cmd(&s,0,0,0,0,false)&INT_CMDRDY); assert(s.fault_used);
        close_model(&s,&b); printf("PASS injected %s and fault reset policy\n",names[i]);
    }
    PD10MSDCState s; BlockBackend b;
    open_model(&s,&b,false,false,"clock-timeout"); wr(&s,CFG,CFG_MODE|CFG_CKPDN|CFG_PIO); step(2000000000);
    assert(!(rd(&s,CFG)&CFG_CKSTB)); assert(cmd(&s,0,0,0,0,false)&INT_CMDTMO);
    close_model(&s,&b); puts("PASS clock stability timeout");
}
static void writes(void)
{
    PD10MSDCState s; BlockBackend b; uint8_t expected[512],actual[512];
    open_model(&s,&b,false,true,"none"); setup(&s); pattern(expected,9123,512);
    for(unsigned fail=0;fail<2;fail++) {
        b.fail_write=fail;
        assert(cmd(&s,24,9123,1,1,true)&INT_CMDRDY);
        for(unsigned n=0;n<512;n+=128) {
            for(unsigned j=0;j<128;j+=4) {
                uint32_t v=(uint32_t)expected[n+j]|(uint32_t)expected[n+j+1]<<8|
                           (uint32_t)expected[n+j+2]<<16|(uint32_t)expected[n+j+3]<<24;
                wr(&s,TXDATA,v);
            }
            step(1000);
        }
        if(fail) { assert(rd(&s,INT)&INT_DATTO); assert(!(rd(&s,INT)&INT_XFER)); }
        else {
            assert(rd(&s,INT)&INT_XFER); assert(!(rd(&s,PS)&(1u<<16))); assert(rd(&s,STS)&1);
            step(50000); assert(rd(&s,PS)&(1u<<16)); assert(!(rd(&s,STS)&1));
            assert(!blk_pread(&b,9123*512,512,actual,0)); assert(!memcmp(expected,actual,512));
        }
    }
    close_model(&s,&b); puts("PASS PIO write, real file bytes, R1b busy and backend write failure");
}
static void sd_stop_range(void)
{
    PD10MSDCState s; BlockBackend b; uint8_t p[4096],expected[4096];
    open_model(&s,&b,false,false,"sd-stop-range"); setup(&s);
    /* A real address error belongs to CMD18 and cannot arm this status. */
    assert(cmd(&s,18,b.length/512-1,1,2,false)&INT_CMDRDY);
    assert(rd(&s,RESP0)&R1_RANGE); assert(!(rd(&s,INT)&INT_XFER));
    assert(!s.fault_used);
    assert(cmd(&s,17,7936,1,1,false)&INT_CMDRDY);
    assert(drain(&s,p,512,4)==512); assert(!s.fault_used);
    /* An early STOP and a backend read error must not consume the profile. */
    assert(cmd(&s,18,7936,1,8,false)&INT_CMDRDY);
    assert(drain(&s,p,128,4)==128);
    assert(cmd(&s,12,0,7,0,false)&INT_CMDRDY);
    assert(!(rd(&s,RESP0)&R1_RANGE)); assert(!s.fault_used);
    b.fail_read=true;
    assert(cmd(&s,18,7936,1,8,false)&INT_DATTO);
    assert(cmd(&s,12,0,7,0,false)&INT_CMDRDY);
    assert(rd(&s,RESP0)&R1_ERROR); assert(!(rd(&s,RESP0)&R1_RANGE));
    assert(!s.fault_used); b.fail_read=false;
    assert(cmd(&s,18,7936,1,8,false)&INT_CMDRDY);
    assert(rd(&s,RESP0)==0x900); /* accepted while in TRAN */
    assert(drain(&s,p,sizeof(p),4)==sizeof(p));
    pattern(expected,7936,sizeof(p)); assert(!memcmp(p,expected,sizeof(p)));
    assert(rd(&s,INT)&INT_XFER); assert(!(rd(&s,INT)&(INT_DATCRC|INT_DATTO)));
    assert(rd(&s,STS)&1);
    assert(cmd(&s,12,0,7,0,false)&INT_CMDRDY);
    assert(rd(&s,RESP0)==0x80000b00); /* raw recorded STOP status in DATA */
    assert(!(rd(&s,STS)&1)); assert(rd(&s,PS)&(1u<<16)); assert(s.fault_used);
    assert(cmd(&s,13,0x10000,1,0,false)&INT_CMDRDY); assert(rd(&s,RESP0)==0x900);
    assert(cmd(&s,18,7936,1,8,false)&INT_CMDRDY);
    assert(drain(&s,p,sizeof(p),4)==sizeof(p));
    assert(cmd(&s,12,0,7,0,false)&INT_CMDRDY); assert(rd(&s,RESP0)==0xb00);
    wr(&s,CFG,rd(&s,CFG)|CFG_RST); step(1000); assert(s.fault_used);
    assert(cmd(&s,0,0,0,0,false)&INT_CMDRDY); assert(s.fault_used);
    close_model(&s,&b);
    /* A global fault property must not alter eMMC behavior. */
    open_model(&s,&b,true,false,"sd-stop-range"); setup(&s);
    assert(cmd(&s,18,7936,1,8,false)&INT_CMDRDY);
    assert(drain(&s,p,sizeof(p),4)==sizeof(p));
    assert(cmd(&s,12,0,7,0,false)&INT_CMDRDY);
    assert(!(rd(&s,RESP0)&R1_RANGE)); assert(!s.fault_used);
    close_model(&s,&b);
    puts("PASS SD completed-read STOP OUT_OF_RANGE: raw status, bytes, busy release, bounds/error guards, one-shot and eMMC isolation");
}
int main(void)
{
    good_reads(false); good_reads(true); errors_and_irq(); faults(); writes(); sd_stop_range();
    puts("PASS: actual MSDC C model with host plumbing adapter (not QEMU boot)"); return 0;
}
