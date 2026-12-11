/* SPDX-License-Identifier: GPL-2.0-only */
/* Model linked unchanged. Python/zlib vectors are independent of both C sides. */
#include "pd10-mt6620.h"
#include "pd10-mt6620-proto.h"
#include "mt6620-vectors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line%d: %s\n", __LINE__, #x); exit(1); } } while (0)
static PD10MT6620 s, before, booted;
static uint8_t wire[4096], out[4096], helper[4096], payload[2048];
static unsigned groups;
static void passed(const char *name) { groups++; printf("PASS MT6620: %s\n", name); }
static uint32_t direct(bool w, unsigned fn, unsigned addr, uint8_t v, bool raw)
{ return pd10_mt6620_cmd52(&s, (w ? 1U << 31 : 0) | fn << 28 | (raw ? 1U << 27 : 0) | addr << 9 | v); }
static uint8_t byte(unsigned addr)
{ uint32_t r=direct(false,0,addr,0,false); CHECK(!(r & ~255U)); return r; }
static void wb(unsigned addr,uint8_t v) { CHECK(direct(true,0,addr,v,false)==v); }
static void put(uint8_t *p,uint32_t v) { p[0]=v; p[1]=v>>8; p[2]=v>>16; p[3]=v>>24; }
static uint32_t get(const uint8_t *p) { return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static uint32_t wr(unsigned a,uint32_t v)
{ uint8_t b[4];put(b,v);return pd10_mt6620_cmd53(&s,true,1,a,true,b,4); }
static uint32_t rd(unsigned a)
{ uint8_t b[4];CHECK(!pd10_mt6620_cmd53(&s,false,1,a,true,b,4));return get(b); }
static uint32_t tx(unsigned a,size_t n) { return pd10_mt6620_cmd53(&s,true,1,a,false,wire,n); }
static uint32_t rx(unsigned a,size_t n) { return pd10_mt6620_cmd53(&s,false,1,a,false,out,n); }
static void snapshot(void) { memcpy(&before,&s,sizeof(s)); }
static void unchanged(void) { CHECK(!memcmp(&before,&s,sizeof(s))); }
static void setup(void)
{
    pd10_mt6620_reset(&s);wb(2,2);wb(0x110,0);wb(0x111,1);
    CHECK(direct(true,1,5,2,false)==2 && direct(false,1,5,0,false)==1);
}
static size_t vector(unsigned index)
{
    size_t off=index*2048U,n=159280U-off,j,physical;
    CHECK(index<78);if(n>2048)n=2048;physical=(n+24+255)/256*256;
    memset(wire,0,sizeof(wire));put(wire,n+24);wire[4]=1;wire[5]=index+1;
    put(wire+8,0x10008000U+off);put(wire+12,n);put(wire+16,vector_crc[index]);put(wire+20,0x80000001U);
    for(j=0;j<n;j++)payload[j]=((off+j)*37+0x5a)&255;
    memcpy(wire+24,payload,n);
    CHECK(pd10_fw_download(helper,payload,off,index+1)==physical);
    CHECK(!memcmp(helper,wire,physical));return physical;
}
static void ack(unsigned seq,unsigned status)
{
    CHECK(rd(0x48)==8);memset(out,0xa5,16);CHECK(!rx(0x30,8));
    CHECK(out[0]==8&&!out[1]&&out[2]==1&&out[3]==seq&&out[4]==status);
    CHECK(!out[5]&&!out[6]&&!out[7]&&out[8]==0xa5);
}
static void start(void)
{
    memset(wire,0,16);wire[0]=16;wire[4]=2;wire[5]=79;
    CHECK(pd10_fw_start(helper,79)==16&&!memcmp(helper,wire,16));CHECK(!tx(0x28,16));
}
static void load_image(void)
{
    unsigned i;
    for(i=0;i<78;i++){
        size_t n=vector(i);CHECK(!tx(0x28,n));CHECK(!(rd(0)&(1U<<21)));ack(i+1,0);
        if((i+1)%8==0)CHECK(rd(0x20)==8);
    }
    CHECK(rd(0x20)==6&&rd(0x24)==0);
}
static void restore_boot(void) { memcpy(&s,&booted,sizeof(s)); }
static size_t lab_record(size_t logical)
{
    size_t i,n=logical<256?(logical+3)&~(size_t)3:(logical+255)/256*256;
    CHECK(logical>=16&&logical<4096);memset(wire,0,sizeof(wire));
    wire[0]=logical;wire[1]=logical>>8;wire[4]=0xfe;wire[5]=91;memcpy(wire+8,"PD10LAB\0",8);
    for(i=16;i<logical;i++)wire[i]=i*19+3;
    return n;
}
static void test_cis(void)
{
    unsigned fn,ptr,count;pd10_mt6620_reset(&s);
    CHECK(byte(0)==0x22&&byte(8)==0x12&&byte(0x13)==0);
    for(fn=0;fn<2;fn++){
        bool manfid=false,funce=false;unsigned off=fn*0x100;
        ptr=byte(off+9)|(unsigned)byte(off+10)<<8|(unsigned)byte(off+11)<<16;
        for(count=0;count<10;count++){
            unsigned tag=byte(ptr++),n,i;uint8_t data[64];if(tag==0xff)break;
            n=byte(ptr++);CHECK(n<=sizeof(data));for(i=0;i<n;i++)data[i]=byte(ptr++);
            if(tag==0x20){CHECK(n==4&&data[0]==0x7a&&data[1]==3&&data[2]==0x0a&&data[3]==2);manfid=true;}
            if(tag==0x22){
                CHECK(data[0]==fn);
                if(!fn)CHECK(n==4&&(data[1]|data[2]<<8)==512&&data[3]==0x32);
                else CHECK(n==42&&(data[12]|data[13]<<8)==512&&data[28]==10);
                funce=true;
            }
        }
        CHECK(count<10&&manfid&&funce);
    }
    CHECK(direct(true,0,0x1000,0,false)==PD10_MT6620_R5_ILLEGAL);
    CHECK(direct(false,0,0x1ffff,0,false)==PD10_MT6620_R5_RANGE);
    passed("independent CIS walk: identity, max blocks, speed and enable timeout");
}
static void test_direct(void)
{
    pd10_mt6620_reset(&s);
    CHECK(pd10_mt6620_validate(&s,false,1,0,true,4)==PD10_MT6620_R5_ERROR);
    CHECK(direct(false,2,0,0,false)==PD10_MT6620_R5_FUNCTION);
    CHECK(pd10_mt6620_cmd52(&s,1U<<26)==PD10_MT6620_R5_ILLEGAL);
    CHECK(direct(true,0,2,2,true)==2&&byte(3)==2);wb(0x110,0);wb(0x111,1);
    CHECK(pd10_mt6620_block_size(&s,1)==256&&!pd10_mt6620_block_size(&s,7));
    wb(7,0x82);CHECK(pd10_mt6620_bus_width(&s)==4);snapshot();
    CHECK(direct(true,0,7,1,true)==PD10_MT6620_R5_ERROR);
    CHECK(direct(true,0,2,4,true)==PD10_MT6620_R5_ERROR);unchanged();
    passed("CMD52 enable/RAW/block-size/bus-width and invalid arguments without mutation");
}
static void test_ownership(void)
{
    setup();CHECK(rd(0)==0x00116620);CHECK(direct(true,1,5,1,false)==1);
    CHECK(!s.driver_own&&!wr(4,2));
    CHECK(pd10_mt6620_validate(&s,false,1,0x48,true,4)==PD10_MT6620_R5_ERROR);
    CHECK(pd10_mt6620_set_fault(&s,"ownership-timeout"));
    CHECK(direct(true,1,5,2,false)==2&&direct(false,1,5,0,false)==0);
    CHECK(!wr(4,0x100));CHECK(pd10_mt6620_set_fault(&s,"none"));
    CHECK(!wr(4,0x200)&&s.driver_own);CHECK(wr(4,0x300)==PD10_MT6620_R5_ERROR);
    CHECK(wr(0x0c,1U<<16)==PD10_MT6620_R5_ILLEGAL);
    CHECK(!pd10_mt6620_set_fault(&s,"made-up-fault")&&s.fault==PD10_MT6620_FAULT_NONE);
    passed("ownership/timeout/byte control and cleanup without ownership");
}
static void test_firmware_rejects(void)
{
    size_t n;setup();n=vector(0);wire[24]^=1;
    CHECK(!tx(0x28,n));ack(1,2);CHECK(!s.firmware_received&&s.next_fw_seq==1);
    n=vector(0);wire[8]^=4;CHECK(!tx(0x28,n));ack(1,1);
    n=vector(0);wire[20]=0;CHECK(!tx(0x28,n));ack(1,1);
    n=vector(0);wire[n-1]=1;CHECK(tx(0x28,n)==PD10_MT6620_R5_ILLEGAL);
    n=vector(0);wire[4]=9;CHECK(!tx(0x28,n));ack(1,4);
    start();ack(79,1);CHECK(!s.firmware_started);
    n=vector(0);CHECK(!tx(0x28,n));ack(1,0);
    CHECK(s.firmware_received==2048&&!memcmp(s.firmware_image,payload,2048));
    CHECK(!tx(0x28,n));ack(1,1);CHECK(s.firmware_received==2048&&s.next_fw_seq==2);
    passed("CRC/order/address/mode/padding/unknown CID and early START fail without false READY");
}
static void test_ack_queue(void)
{
    unsigned i;size_t n;setup();
    for(i=0;i<8;i++){n=vector(i);CHECK(!tx(0x28,n));}
    CHECK(rd(0x20)==8&&rd(0x20)==0);n=vector(8);snapshot();
    CHECK(tx(0x28,n)==PD10_MT6620_R5_ERROR);unchanged();
    ack(1,0);CHECK(!tx(0x28,n));for(i=2;i<=9;i++)ack(i,0);
    CHECK(rd(0x48)==0&&rd(0x20)==1);
    passed("bounded ACK queue, retry after dequeue, ring wrap and read-clear credits");
}
static void test_full_firmware(void)
{
    unsigned i;setup();load_image();CHECK(s.firmware_received==159280&&s.next_fw_seq==79);
    for(i=0;i<159280;i++)CHECK(s.firmware_image[i]==((i*37+0x5a)&255));
    start();CHECK(rd(0)==0x00316620&&rd(0x48)==0);CHECK(rd(0x20)==1);(void)rd(0x10);
    memcpy(&booted,&s,sizeof(s));
    /* START has no ACK: pending older ACKs must not cause a false rejection. */
    setup();
    for(i=0;i<78;i++){
        size_t n=vector(i);CHECK(!tx(0x28,n));if(i<70)ack(i+1,0);
    }
    CHECK(s.rx[0].count==8);start();CHECK((rd(0)&(1U<<21))&&s.rx[0].count==8);
    passed("78 independent CRC/wire vectors match production helper; full START gates READY without extra ACK");
}
static void test_fw_faults(void)
{
    const char *names[]={"fw-crc","fw-drop-ack","fw-bad-ack","fw-bad-length"};unsigned i;
    for(i=0;i<4;i++){
        size_t n;setup();CHECK(pd10_mt6620_set_fault(&s,names[i]));n=vector(0);CHECK(!tx(0x28,n));
        if(!i){ack(1,2);CHECK(!s.firmware_received);}
        else if(i==1)CHECK(rd(0x48)==0&&s.firmware_received==2048);
        else {CHECK(!rx(0x30,8));CHECK(i==2?out[3]==2:out[0]==0);}
        CHECK(!(rd(0)&(1U<<21)));
    }
    setup();CHECK(pd10_mt6620_set_fault(&s,"fw-no-ready"));load_image();start();
    CHECK(!s.firmware_started&&rd(0x48)==0);
    passed("CRC/dropped ACK/wrong sequence/malformed ACK/no-READY faults");
}
static void test_loopback(void)
{
    const size_t lengths[]={16,93,600,4095};unsigned i;size_t n;
    restore_boot();n=lab_record(93);CHECK(tx(0x28,n)==PD10_MT6620_R5_ILLEGAL);
    CHECK(!s.rx[0].count&&!s.lab_echoes);pd10_mt6620_set_lab_loopback(&s,true);
    for(i=0;i<sizeof(lengths)/sizeof(lengths[0]);i++){
        n=lab_record(lengths[i]);CHECK(!tx(0x28,n));CHECK(rd(0x48)==lengths[i]);
        memset(out,0xa5,sizeof(out));CHECK(!rx(0x30,n));CHECK(!memcmp(out,wire,n)&&rd(0x20)==1);
    }
    CHECK(s.lab_echoes==4&&!s.tx.count);
    passed("lab loopback opt-in, DWORD/block padding and maximum logical/wire lengths");
}
static void test_irq(void)
{
    restore_boot();memset(wire,0x42,12);CHECK(!pd10_mt6620_inject_rx(&s,0,wire,12));
    CHECK(!byte(5)&&!pd10_mt6620_irq_pending(&s));CHECK(!wr(4,1)&&!byte(5));
    CHECK(!wr(0x14,6)&&byte(5)==2&&!pd10_mt6620_irq_pending(&s));
    wb(4,1);CHECK(!pd10_mt6620_irq_pending(&s));wb(4,2);CHECK(!pd10_mt6620_irq_pending(&s));
    wb(4,3);CHECK(pd10_mt6620_irq_pending(&s));snapshot();
    CHECK(!pd10_mt6620_validate(&s,false,1,0x10,true,4));unchanged();
    CHECK(rd(0x10)==2&&!pd10_mt6620_irq_pending(&s)&&rd(0x48)==12);
    CHECK(!wr(0x0c,2));CHECK(!pd10_mt6620_inject_rx(&s,0,wire,12));
    CHECK(!pd10_mt6620_inject_rx(&s,1,wire,12));CHECK(rd(0x10)==6&&rd(0x10)==6);
    CHECK(!wr(0x10,2)&&rd(0x10)==4&&pd10_mt6620_irq_pending(&s));
    CHECK(!wr(0x10,4)&&!pd10_mt6620_irq_pending(&s));
    CHECK(!rx(0x30,12)&&pd10_mt6620_irq_pending(&s));
    passed("CCCR/HIF interrupt gates, read-clear/W1C isolation and queued RX relatch");
}
static void test_rx_atomic(void)
{
    restore_boot();memset(wire,0x7b,17);CHECK(!pd10_mt6620_inject_rx(&s,1,wire,17));
    snapshot();memset(out,0xa5,sizeof(out));CHECK(rx(0x34,16)==PD10_MT6620_R5_ERROR);
    CHECK(pd10_mt6620_cmd53(&s,false,1,0x34,true,out,20)==PD10_MT6620_R5_ERROR);
    CHECK(!pd10_mt6620_validate(&s,false,1,0x34,false,20));unchanged();CHECK(out[0]==0xa5);
    CHECK(pd10_mt6620_set_fault(&s,"rx-truncated"));snapshot();
    CHECK(rx(0x34,20)==PD10_MT6620_R5_ERROR);unchanged();
    CHECK(pd10_mt6620_set_fault(&s,"none"));CHECK(!rx(0x34,20));
    CHECK(!memcmp(out,wire,17)&&!out[17]&&!out[18]&&!out[19]&&out[20]==0xa5);
    CHECK(rd(0x48)==0);CHECK(!pd10_mt6620_inject_rx(&s,1,wire,17));
    CHECK(!rx(0x34,17)&&!memcmp(out,wire,17));
    passed("RX exact-byte/padded lengths, non-mutating preflight and no partial dequeue on fault");
}
static void test_rx_queues(void)
{
    unsigned i,port;restore_boot();
    for(port=0;port<2;port++){
        for(i=0;i<8;i++){wire[0]=i;CHECK(!pd10_mt6620_inject_rx(&s,port,wire,4));}
        snapshot();CHECK(pd10_mt6620_inject_rx(&s,port,wire,4)==PD10_MT6620_R5_ERROR);unchanged();
        for(i=0;i<8;i++){CHECK(!rx(0x30+port*4,4));CHECK(out[0]==i);}
        for(i=0;i<17;i++){
            wire[0]=i;CHECK(!pd10_mt6620_inject_rx(&s,port,wire,4));CHECK(!rx(0x30+port*4,4));CHECK(out[0]==i);
        }
    }
    CHECK(pd10_mt6620_inject_rx(&s,0,wire,4096)==PD10_MT6620_R5_RANGE);
    CHECK(pd10_mt6620_inject_rx(&s,2,wire,4)==PD10_MT6620_R5_RANGE);
    CHECK(pd10_mt6620_inject_rx(&s,0,NULL,4)==PD10_MT6620_R5_RANGE);
    passed("both bounded RX queues: overflow, order and repeated ring wrap");
}
static void command_record(unsigned tc)
{
    memset(wire,0,20);wire[0]=20;wire[3]=0x40|(tc<<2);
    wire[4]=0xee;wire[5]=1;wire[6]=0x67;wire[8]=0x99;
}
static void test_tx(void)
{
    unsigned i;size_t n;restore_boot();command_record(4);
    CHECK(tx(0x28,20)==PD10_MT6620_R5_ILLEGAL);
    for(i=0;i<8;i++){wire[8]=i;CHECK(!tx(0x2c,20));}
    CHECK(!s.rx[0].count&&!s.rx[1].count&&!(rd(0x10)&1));snapshot();
    CHECK(tx(0x2c,20)==PD10_MT6620_R5_ERROR);
    CHECK(pd10_mt6620_take_tx(&s,out,19,&n)==PD10_MT6620_R5_ERROR&&n==20);unchanged();
    for(i=0;i<8;i++)CHECK(!pd10_mt6620_take_tx(&s,out,sizeof(out),&n)&&n==20&&out[8]==i);
    CHECK(rd(0x20)==0&&rd(0x24)==8&&rd(0x24)==0);CHECK(rd(0x10)&1);
    for(i=0;i<6;i++){
        command_record(i);CHECK(!tx(i==4?0x2c:0x28,20));CHECK(!pd10_mt6620_take_tx(&s,out,sizeof(out),&n));
    }
    CHECK(rd(0x20)==0x01010101&&rd(0x24)==0x0101);
    passed("WIFI_CMD/TC ports, observable bounded TX and per-TC completion; no fake replies");
}
static void test_credit_faults(void)
{
    size_t n;unsigned i;restore_boot();command_record(4);
    CHECK(!tx(0x2c,20));CHECK(!pd10_mt6620_take_tx(&s,out,sizeof(out),&n));
    CHECK(pd10_mt6620_set_fault(&s,"tx-no-credit"));
    CHECK(rd(0x24)==0&&s.tx_released[4]==1);snapshot();
    CHECK(tx(0x2c,20)==PD10_MT6620_R5_ERROR);unchanged();
    CHECK(pd10_mt6620_set_fault(&s,"none")&&rd(0x24)==1);
    for(i=0;i<255;i++){CHECK(!tx(0x2c,20));CHECK(!pd10_mt6620_take_tx(&s,out,sizeof(out),&n));}
    CHECK(!tx(0x2c,20));CHECK(pd10_mt6620_take_tx(&s,out,sizeof(out),&n)==PD10_MT6620_R5_ERROR);
    CHECK(s.tx.count==1&&rd(0x24)==255);
    CHECK(!pd10_mt6620_take_tx(&s,out,sizeof(out),&n)&&rd(0x24)==1);
    passed("credit starvation and eight-bit completion counter backpressure without wrap/loss");
}
static void test_resets(void)
{
    restore_boot();pd10_mt6620_set_lab_loopback(&s,true);CHECK(pd10_mt6620_set_fault(&s,"fw-no-ready"));
    wb(6,1);CHECK(s.firmware_started);wb(6,8);
    CHECK(!s.firmware_started&&!s.firmware_received&&!s.io_enable&&!s.driver_own);
    CHECK(s.lab_loopback&&s.fault==PD10_MT6620_FAULT_FW_NO_READY&&!pd10_mt6620_irq_pending(&s));
    CHECK(pd10_mt6620_bus_width(&s)==1&&pd10_mt6620_block_size(&s,1)==0);
    restore_boot();wb(2,0);CHECK(!s.firmware_started&&!s.rx[0].count&&!s.tx.count);
    wb(2,2);CHECK(!s.driver_own&&s.next_fw_seq==1);
    pd10_mt6620_reset(&s);CHECK(!s.lab_loopback&&s.fault==PD10_MT6620_FAULT_NONE);
    passed("function disable/abort/card reset distinctions and scenario persistence across CMD52 reset");
}
static void test_preflight(void)
{
    restore_boot();memset(out,0xa5,sizeof(out));CHECK(pd10_mt6620_set_fault(&s,"cmd53-crc"));snapshot();
    CHECK(pd10_mt6620_validate(&s,false,1,0,true,4)==PD10_MT6620_R5_CRC);
    CHECK(pd10_mt6620_cmd53(&s,false,1,0,true,out,4)==PD10_MT6620_R5_CRC);unchanged();CHECK(out[0]==0xa5);
    CHECK(pd10_mt6620_set_fault(&s,"none"));snapshot();
    CHECK(pd10_mt6620_validate(&s,false,1,0,true,0)==PD10_MT6620_R5_RANGE);
    CHECK(pd10_mt6620_validate(&s,false,1,0,true,SIZE_MAX)==PD10_MT6620_R5_RANGE);
    CHECK(pd10_mt6620_validate(&s,false,2,0,true,4)==PD10_MT6620_R5_FUNCTION);
    CHECK(pd10_mt6620_validate(&s,false,1,0x100,true,4)==PD10_MT6620_R5_ILLEGAL);
    CHECK(pd10_mt6620_validate(&s,false,1,0x20000,true,4)==PD10_MT6620_R5_RANGE);
    CHECK(pd10_mt6620_cmd53(&s,false,1,0,true,NULL,4)==PD10_MT6620_R5_ERROR);unchanged();
    passed("non-mutating bounds and command CRC failures leave payload/state untouched");
}
int main(void)
{
    test_cis();test_direct();test_ownership();test_firmware_rejects();test_ack_queue();
    test_full_firmware();test_fw_faults();test_loopback();test_irq();test_rx_atomic();
    test_rx_queues();test_tx();test_credit_faults();test_resets();test_preflight();
    printf("PASS: %u actual MT6620 model groups; host C only, no firmware CPU, RF or association.\n",groups);
    return 0;
}
