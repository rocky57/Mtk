/* SPDX-License-Identifier: GPL-2.0-only
 * PD10 MT6620 single-patch WMT UART transport for Linux userspace.
 * Protocol: stock PD10 mtk_stp_wmt.ko + MT6620 vendor reference, old
 * single-patch initialization branch. No Android kernel ABI or fake HCI.
 */
#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define WMT 4
#define GPS 2
#define BT 0
#define MAX_FRAME 4095
#define TIMEOUT_MS 2500
struct link { int fd; bool full, discard_bt; uint8_t txseq, rxnext, ack; };
struct frame { uint8_t type,seq,ack; bool nak, firmware; size_t len; uint8_t data[MAX_FRAME]; };
static void fail(const char *s) { fprintf(stderr,"WMT FAIL: %s (%s)\n",s,strerror(errno)); exit(1); }
static void check(bool ok,const char *s) { if(!ok){errno=EPROTO;fail(s);} }
static int64_t now_ms(void) { struct timespec t; if(clock_gettime(CLOCK_MONOTONIC,&t))fail("clock");return (int64_t)t.tv_sec*1000+t.tv_nsec/1000000; }
static void io_exact(int fd,void *buf,size_t len,bool tx,int64_t deadline)
{
 uint8_t *p=buf;
 while(len){
  int64_t left=deadline-now_ms(); if(left<=0){errno=ETIMEDOUT;fail(tx?"UART TX":"UART RX");}
  struct pollfd f={.fd=fd,.events=tx?POLLOUT:POLLIN};
  int rc=poll(&f,1,(int)left); if(rc<0&&errno==EINTR)continue;
  if(rc==0){errno=ETIMEDOUT;fail("UART timeout");} if(rc<0)fail("poll");
  if(!(f.revents&f.events)){errno=EIO;fail("UART disconnected");}
  ssize_t n=tx?write(fd,p,len):read(fd,p,len);
  if(n<0&&(errno==EAGAIN||errno==EINTR))continue;
  if(n<=0){if(!n)errno=EIO;fail(tx?"write":"read");} p+=n;len-=(size_t)n;
 }
}
static uint16_t crc16(const uint8_t *p,size_t n)
{
 uint16_t c=0;while(n--){c^=*p++;for(int i=0;i<8;i++)c=(uint16_t)((c>>1)^((c&1)?0xa001:0));}return c;
}
static void put32(uint8_t *p,uint32_t v){for(int i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8));}
static uint32_t get32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void send_frame(struct link *l,uint8_t type,const uint8_t *p,size_t n,int64_t end)
{
 uint8_t b[MAX_FRAME+6];check(n>0&&n<=MAX_FRAME&&type<7,"STP TX bounds");
 b[0]=l->full?(uint8_t)(0x80|(l->txseq<<3)|l->ack):0x80;
 b[1]=(uint8_t)((type<<4)|(n>>8)); b[2]=(uint8_t)n;
 b[3]=l->full?(uint8_t)(b[0]+b[1]+b[2]):0;
 memcpy(b+4,p,n);uint16_t c=l->full?crc16(p,n):0;b[4+n]=(uint8_t)c;b[5+n]=(uint8_t)(c>>8);
 io_exact(l->fd,b,n+6,true,end);
}
static void receive_frame(struct link *l,struct frame *f,int64_t end)
{
 uint8_t h[4],c[2]; unsigned skip=0;
 do {io_exact(l->fd,h,1,false,end);check(++skip<=64,"too many STP delimiters");}while(h[0]==0x55||h[0]==0x7f);
 check((h[0]&0xc0)==0x80,"STP sync");io_exact(l->fd,h+1,3,false,end);
 f->type=(h[1]>>4)&7; f->len=((size_t)(h[1]&15)<<8)|h[2];f->seq=(h[0]>>3)&7;f->ack=h[0]&7;
 check(f->type<7,"STP task");
 f->nak=!!(h[1]&0x80);f->firmware=f->type==5||f->type==6;
 /* Vendor MTKSTP_FW_MSG bypasses both checksums AND the reliable stream's
  * sequence/ACK handling. Its two trailer bytes are discarded, not a CRC.
  * Consume them even when the UART split is exactly at the payload end. */
 if(f->firmware){
  check(f->len<=2048,"firmware STP message bounds");
  if(f->type==5&&!f->len)return; /* unsolicited reset/assert: fail below */
  io_exact(l->fd,f->data,f->len,false,end);io_exact(l->fd,c,2,false,end);return;
 }
 check(l->full||!f->nak,"mandatory STP NAK");
 if(l->full)check(h[3]==(uint8_t)(h[0]+h[1]+h[2]),"STP header checksum");
 else check(h[0]==0x80&&h[3]==0,"mandatory STP header");
 if(!f->len){check(l->full&&f->type==0,"unexpected zero-length STP");return;}
 io_exact(l->fd,f->data,f->len,false,end);io_exact(l->fd,c,2,false,end);
 check(((uint16_t)c[0]|(uint16_t)c[1]<<8)==(l->full?crc16(f->data,f->len):0),"STP payload CRC");
}
static bool consume_firmware_message(const struct frame *f)
{
 static unsigned info_count;
 if(!f->firmware)return false;
 if(f->type==5){errno=EIO;fail("MT6620 firmware assert/reset; radio restart required");}
 /* Firmware log content may contain private data. Keep bounded metadata,
  * never treat it as a WMT response or fabricate an ACK for it. */
 if(info_count<8)fprintf(stderr,"STP firmware INFO: %zu bytes consumed outside ACK sequence\n",f->len);
 else if(info_count==8)fputs("STP firmware INFO: further log notices suppressed\n",stderr);
 if(info_count<9)info_count++;
 return true;
}
static void send_ack(struct link *l,int64_t end)
{
 uint8_t b[4]={(uint8_t)(0x80|l->ack),0,0,(uint8_t)(0x80|l->ack)};io_exact(l->fd,b,sizeof b,true,end);
}
/* One transaction in flight. ACK each data frame, accept duplicates only
 * of the last received frame, never retry a state-changing command blindly. */
static void exchange(struct link *l,uint8_t type,const uint8_t *cmd,size_t n,uint8_t *out,size_t expected,bool raw)
{
 int64_t end=now_ms()+TIMEOUT_MS;bool acked=!l->full,got=false;struct frame f;
 if(raw){check(!l->full&&n==1&&cmd[0]==0xff,"raw wake only");uint8_t b=0xff;io_exact(l->fd,&b,1,true,end);}else send_frame(l,type,cmd,n,end);
 while(!acked||!got){
  receive_frame(l,&f,end);
  if(consume_firmware_message(&f))continue;
  check(!f.nak,"STP command NAK; no blind WMT replay");
  if(l->full){
   if(f.ack==l->txseq)acked=true;
   else check(f.ack==((l->txseq+7)&7),"unexpected ACK sequence");
   if(!f.len)continue;
   if(f.seq==l->rxnext){l->ack=f.seq;l->rxnext=(uint8_t)((f.seq+1)&7);send_ack(l,end);}
   else if(f.seq==l->ack){send_ack(l,end);continue;}else check(false,"out-of-order STP sequence");
  }
  if(l->discard_bt&&f.type==BT)continue;
  check(f.type==type&&!got&&f.len==expected,"unexpected STP event task/length");
  memcpy(out,f.data,f.len);got=true;
 }
 if(l->full)l->txseq=(uint8_t)((l->txseq+1)&7);
}
static void command(struct link *l,const uint8_t *cmd,size_t n,const uint8_t *expect,size_t k)
{
 uint8_t evt[256];check(k<=sizeof evt,"event bounds");exchange(l,WMT,cmd,n,evt,k,false);
 if(memcmp(evt,expect,k)){fprintf(stderr,"WMT opcode 0x%02x unexpected response (status %u)\n",cmd[1],evt[4]);check(false,"WMT event mismatch");}
}
#define CMD(l,cmd,evt) command(l,cmd,sizeof(cmd),evt,sizeof(evt))
static uint32_t read_reg(struct link *l,uint32_t addr)
{
 uint8_t cmd[20]={1,8,16,0,2,1,0,1},evt[16];put32(cmd+8,addr);put32(cmd+16,0xffff);
 exchange(l,WMT,cmd,sizeof cmd,evt,sizeof evt,false);
 check(!memcmp(evt,(uint8_t[]){2,8,12,0,0,0,0,1},8)&&get32(evt+8)==addr,"WMT register response");return get32(evt+12)&0xffff;
}
static void patch(struct link *l,const char *dir,uint32_t rev)
{
 /* MediaTek mt6620_info_table: E4 (8A11) uses E3 patch (8A10).
  * Keep the physical HVR separate from the patch-header version. */
 uint32_t patch_rev=rev==0x8a11?0x8a10:rev;
 const char *name=patch_rev==0x8a10?"mt6620_patch_e3_hdr.bin":patch_rev==0x8a30?"mt6620_patch_e6_hdr.bin":NULL;
 check(name!=NULL,"no exact stock patch for reported HW revision");char path[512];
 check(snprintf(path,sizeof path,"%s/%s",dir,name)>0&&strlen(dir)+strlen(name)+2<=sizeof path,"firmware path");
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)fail("open stock firmware");struct stat st;
 if(fstat(fd,&st))fail("firmware stat");check(S_ISREG(st.st_mode)&&st.st_size==(patch_rev==0x8a10?42956:39976),"stock firmware length");
 uint8_t *b=malloc((size_t)st.st_size);if(!b)fail("malloc");size_t got=0;
 while(got<(size_t)st.st_size){ssize_t n=read(fd,b+got,(size_t)st.st_size-got);if(n<0&&errno==EINTR)continue;if(n<=0)fail("firmware read");got+=(size_t)n;}close(fd);
 check(b[20]==(patch_rev>>8)&&b[21]==(patch_rev&255),"firmware hardware header");
 const uint8_t expect[]={2,1,1,0,0};uint8_t cmd[1005]={1,1,0,0,0};unsigned count=0;
 for(size_t off=28;off<got;){size_t n=got-off;if(n>1000)n=1000;cmd[2]=(uint8_t)(n+1);cmd[3]=(uint8_t)((n+1)>>8);cmd[4]=off+n==got?3:off==28?1:2;memcpy(cmd+5,b+off,n);command(l,cmd,n+5,expect,sizeof expect);off+=n;count++;}
 printf("WMT PATCH ACK: %s, %u fragments, %zu bytes\n",name,count,got-28);free(b);
}
static void coex(struct link *l)
{
 /* Board values from recovered stock WMT.cfg. Multi-byte PTA values are BE. */
 const uint8_t e[]={2,0x10,1,0,0};
 const uint8_t a[]={1,0x10,4,0,1,3,0,0};
 const uint8_t b[]={1,0x10,11,0,2,0,0,0,0,0xd2,0xc8,0xba,5,5,5};
 const uint8_t c[]={1,0x10,12,0,3,0,0,0,0,0,0xd2,0xc8,0xbf,10,10,10};
 const uint8_t d[]={1,0x10,10,0,4,6,6,12,12,0,10,0,4,0};
 const uint8_t m[]={1,0x10,9,0,5,0,0,0,0,255,255,255,255};
 CMD(l,a,e);CMD(l,b,e);CMD(l,c,e);CMD(l,d,e);CMD(l,m,e);
}
static uint32_t initialize(struct link *l,const char *dir,bool probe_only,bool bt)
{
 const uint8_t baud[]={1,4,1,0,2},baud_e[]={2,4,6,0,0,2,0,0xc2,1,0};
 const uint8_t stp[]={1,4,1,0,4},stp_e[]={2,4,6,0,0,4,0x11,0,0,0};
 uint32_t chip=read_reg(l,0x80000008);check(chip==0x6620,"not MT6620");
 uint32_t rev=read_reg(l,0x80000000),fw=read_reg(l,0x80000004);
 printf("WMT ID ACK: chip=%04x hw=%04x rom=%04x\n",chip,rev,fw);fflush(stdout);
 if(probe_only)return rev;
 check(rev==0x8a10||rev==0x8a11||rev==0x8a30,"unsupported exact patch revision");
 CMD(l,baud,baud_e);CMD(l,stp,stp_e);
 const uint8_t setbaud[]={1,4,5,0,1,0,0xc2,1,0},setbaud_e[]={2,4,2,0,0,1};CMD(l,setbaud,setbaud_e);
 usleep(10000);const uint8_t wake[]={0xff},wake_e[]={2,3,2,0,0,3};uint8_t evt[sizeof wake_e];
 exchange(l,WMT,wake,sizeof wake,evt,sizeof evt,true);check(!memcmp(evt,wake_e,sizeof evt),"wake event");CMD(l,baud,baud_e);
 patch(l,dir,rev);
 const uint8_t reset[]={1,7,1,0,4},reset_e[]={2,7,1,0,0};CMD(l,reset,reset_e);
 coex(l);
 const uint8_t setstp[]={1,4,5,0,3,0xdf,0x0e,0x68,1},setstp_e[]={2,4,2,0,0,3};CMD(l,setstp,setstp_e);
 usleep(10000);l->full=true;l->txseq=0;l->rxnext=0;l->ack=7;
 const uint8_t full_e[]={2,4,6,0,0,4,0xdf,0x0e,0x68,1};CMD(l,stp,full_e);CMD(l,baud,baud_e);
 puts("WMT READY: exact patch, coex and full STP acknowledged (WLAN association not tested)");fflush(stdout);
 if(bt){
  const uint8_t on[]={1,6,2,0,0,1},off[]={1,6,2,0,0,0},func_e[]={2,6,1,0,0};CMD(l,on,func_e);
  const uint8_t hci_reset[]={1,3,12,0},hci_e[]={4,14,4,1,3,12,0};uint8_t r[sizeof hci_e];
  exchange(l,BT,hci_reset,sizeof hci_reset,r,sizeof r,false);check(!memcmp(r,hci_e,sizeof r),"Bluetooth HCI Reset event");CMD(l,off,func_e);puts("BT HCI Reset ACK; BT powered off; no BlueZ device registered");
 }
 return rev;
}
#include "stp-runtime.h"

static bool start_bt(struct link *l)
{
 const uint8_t on[]={1,6,2,0,0,1},off[]={1,6,2,0,0,0},evt[]={2,6,1,0,0};uint8_t r[sizeof evt];
 if(soft_exchange(l,WMT,on,sizeof on,r,sizeof r,TIMEOUT_MS)!=0){
  fprintf(stderr,"BT WMT function-on transport error; WLAN retained\n");return false;
 }
 if(memcmp(r,evt,sizeof r)){
  fprintf(stderr,"BT WMT function-on rejected (status %u); WLAN retained\n",r[4]);return false;
 }
 const uint8_t reset[]={1,3,12,0},done[]={4,14,4,1,3,12,0};
 if(!soft_bt_hci_reset(l,reset,sizeof reset,done,sizeof done,TIMEOUT_MS)){
  l->discard_bt=true;
  (void)soft_exchange(l,WMT,off,sizeof off,r,sizeof r,TIMEOUT_MS);
  l->discard_bt=false;
  fprintf(stderr,"BT HCI Reset failed or rejected; no Linux HCI controller created; WLAN retained\n");return false;
 }
 puts("BT hardware HCI Reset acknowledged; creating Linux transport endpoint");fflush(stdout);return true;
}
static int bt_probe_cmd(void)
{
#ifdef __linux__
 struct pd10_hci_stats {
  uint32_t err_rx,err_tx,cmd_tx,evt_rx,acl_tx,acl_rx,sco_tx,sco_rx,byte_rx,byte_tx;
 };
 struct pd10_hci_dev_info {
  uint16_t dev_id; char name[8]; uint8_t bdaddr[6]; uint32_t flags; uint8_t type;
  uint8_t features[8]; uint32_t pkt_type,link_policy,link_mode;
  uint16_t acl_mtu,acl_pkts,sco_mtu,sco_pkts; struct pd10_hci_stats stat;
 };
 int sk=socket(31,SOCK_RAW,1);
 if(sk<0){printf("BT_IOCTL_SOCKET_ERR=%d (%s)\n",errno,strerror(errno));return 0;}
 (void)fcntl(sk,F_SETFD,FD_CLOEXEC);
 unsigned count=0;
 for(int id=0;id<4;id++){
  struct pd10_hci_dev_info di; memset(&di,0,sizeof di); di.dev_id=(uint16_t)id;
  if(ioctl(sk,_IOR('H',211,int),&di)<0)continue;
  int up_rc=0,up_err=0;
  if(!(di.flags&1)){
   if(ioctl(sk,_IOW('H',201,int),id)<0&&errno!=EALREADY){up_rc=-1;up_err=errno;}
   memset(&di,0,sizeof di); di.dev_id=(uint16_t)id;
   (void)ioctl(sk,_IOR('H',211,int),&di);
  }
  printf("BT_IOCTL_DEV=%.8s bdaddr=%02X:%02X:%02X:%02X:%02X:%02X flags=0x%x up=%u running=%u up_rc=%d up_err=%d acl_mtu=%u cmd_tx=%u evt_rx=%u byte_rx=%u byte_tx=%u err_rx=%u err_tx=%u\n",
         di.name,di.bdaddr[5],di.bdaddr[4],di.bdaddr[3],di.bdaddr[2],di.bdaddr[1],di.bdaddr[0],
         di.flags,di.flags&1U,(di.flags>>2)&1U,up_rc,up_err,di.acl_mtu,
         di.stat.cmd_tx,di.stat.evt_rx,di.stat.byte_rx,di.stat.byte_tx,di.stat.err_rx,di.stat.err_tx);
  count++;
 }
 printf("BT_IOCTL_COUNT=%u\n",count);
 close(sk);
#else
 puts("BT_IOCTL=unsupported_host_os");
#endif
 return 0;
}
int main(int argc,char **argv)
{
 if(argc==2&&!strcmp(argv[1],"bt-probe"))return bt_probe_cmd();
 bool serve=argc>=2&&(!strcmp(argv[1],"serve")||!strcmp(argv[1],"serve-bt"));
 if((serve&&argc!=5)||(!serve&&(argc!=4||(strcmp(argv[1],"probe")&&strcmp(argv[1],"init")&&strcmp(argv[1],"init-bt-test"))))){fprintf(stderr,"Usage: pd10-wmt {probe|init|init-bt-test} UART firmware-dir\n       pd10-wmt {serve|serve-bt} UART firmware-dir ready-file\n       pd10-wmt bt-probe\n");return 2;}
 int fd=open(argv[2],O_RDWR|O_NOCTTY|O_NONBLOCK|O_CLOEXEC);if(fd<0)fail("open UART");
 if(ioctl(fd,TIOCEXCL))fail("exclusive UART");struct termios t;if(tcgetattr(fd,&t))fail("tcgetattr");cfmakeraw(&t);t.c_cflag&=~(CRTSCTS|HUPCL|PARENB|CSTOPB|CSIZE);t.c_cflag|=CS8|CLOCAL|CREAD;
 if(cfsetispeed(&t,B115200)||cfsetospeed(&t,B115200)||tcsetattr(fd,TCSANOW,&t)||tcflush(fd,TCIOFLUSH))fail("UART configure");
 struct link l={.fd=fd,.ack=7};uint32_t rev=initialize(&l,argv[3],!strcmp(argv[1],"probe"),!strcmp(argv[1],"init-bt-test"));
 if(serve){
  int vhci=-1;bool bt_started=false;const char *bt_status="disabled";struct stat st;
  struct sigaction sa={.sa_handler=stop_service};sigemptyset(&sa.sa_mask);
  if(sigaction(SIGTERM,&sa,NULL)||sigaction(SIGINT,&sa,NULL))fail("service signal handlers");
  signal(SIGPIPE,SIG_IGN);atexit(remove_ready);
  if(!strcmp(argv[1],"serve-bt")){
   bt_status="unavailable";
   if(lstat("/dev/vhci",&st)||!S_ISCHR(st.st_mode)||access("/dev/vhci",R_OK|W_OK))
    fprintf(stderr,"BT unavailable: Linux /dev/vhci missing or inaccessible; WLAN retained\n");
   else if((bt_started=start_bt(&l))){
    vhci=create_vhci("/dev/vhci");
    if(vhci<0)fprintf(stderr,"BT VHCI create failed: %s; WLAN retained\n",strerror(errno));
    else bt_status="hci-pending";
   }
  }
  publish_ready(argv[4],rev,bt_status);
  bool pending=service_loop(&l,&vhci,argv[4],rev);
  remove_ready();if(vhci>=0)close(vhci);
  if(bt_started&&!pending){
   const uint8_t off[]={1,6,2,0,0,0},evt[]={2,6,1,0,0};l.discard_bt=true;CMD(&l,off,evt);
  }
  if(pending)fprintf(stderr,"STP stopping with unacknowledged TX; radio owner must reset power before restart\n");
 }
 close(fd);return 0;
}
