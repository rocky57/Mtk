/* SPDX-License-Identifier: GPL-2.0-only
 * Persistent MT6620 STP UART service and hardware HCI bridge.
 * Wire layout: MediaTek-Connectivity/mt6620 ebc1b2b common/core/stp_core.c.
 * Linux interface: drivers/bluetooth/hci_vhci.c at v5.19.
 * VHCI is only a Linux transport endpoint: every controller reply is received
 * from the MT6620 UART. No HCI event, address, scan result or ACK is fabricated.
 */
#ifndef PD10_STP_RUNTIME_H
#define PD10_STP_RUNTIME_H
#include <signal.h>

#define STP_ACK_MS 1500
#define STP_RETRIES 3

static volatile sig_atomic_t service_stop;
static const char *service_ready;
static dev_t ready_dev;
static ino_t ready_ino;
static void stop_service(int sig) { (void)sig; service_stop=1; }
static void remove_ready(void)
{
 struct stat st;
 if(service_ready && !lstat(service_ready,&st) &&
    st.st_dev==ready_dev && st.st_ino==ready_ino) unlink(service_ready);
}
static void publish_ready(const char *path, uint32_t rev, const char *bt)
{
 char tmp[1024],line[160]; struct stat st;
 int n=snprintf(tmp,sizeof tmp,"%s.tmp.%ld",path,(long)getpid());
 check(n>0 && (size_t)n<sizeof tmp,"ready path length");
 int fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
 if(fd<0) fail("create ready file");
 n=snprintf(line,sizeof line,"WMT_READY v1 pid=%ld hw=%04x bluetooth=%s\n",(long)getpid(),rev,bt);
 if(write(fd,line,(size_t)n)!=n || fstat(fd,&st)) { close(fd);unlink(tmp);fail("write ready file"); }
 if(close(fd) || rename(tmp,path)) { unlink(tmp);fail("publish ready file"); }
 ready_dev=st.st_dev;ready_ino=st.st_ino;service_ready=path;
}

/* /dev/vhci is record-oriented. A short write is a broken record, not a
 * request to send its tail as a second HCI packet. */
static int hci_write_record(int fd,const uint8_t *p,size_t n)
{
 int64_t end=now_ms()+TIMEOUT_MS;
 for(;;) {
  ssize_t k=write(fd,p,n);
  if(k==(ssize_t)n)return 0;
  if(k>=0){errno=EIO;return -1;}
  if(errno==EINTR)continue;
  if(errno!=EAGAIN)return -1;
  int64_t left=end-now_ms();
  if(left<=0){errno=ETIMEDOUT;return -1;}
  struct pollfd f={.fd=fd,.events=POLLOUT};
  int rc=poll(&f,1,(int)left);
  if(rc<0&&errno==EINTR)continue;
  if(rc<=0||!(f.revents&POLLOUT)){if(!rc)errno=ETIMEDOUT;return -1;}
 }
}
static size_t h4_header(uint8_t type,bool from_controller)
{
 if(type==2)return 5; /* ACL: H4 + handle + 16-bit length */
 if(type==3)return 4; /* SCO */
 if(type==4&&from_controller)return 3; /* event */
 if(type==1&&!from_controller)return 4; /* command */
 return 0; /* MT6620 has no ISO transport. */
}
static size_t h4_length(const uint8_t *p)
{
 if(p[0]==2)return 5U+p[3]+((size_t)p[4]<<8);
 if(p[0]==4)return 3U+p[2];
 return 4U+p[3];
}
static bool h4_record_ok(const uint8_t *p,size_t n,bool from_controller)
{
 size_t h=n?h4_header(p[0],from_controller):0;
 return h&&n>=h&&n<=MAX_FRAME&&h4_length(p)==n;
}
struct h4_rx { uint8_t data[MAX_FRAME]; size_t used,need; bool header; };
/* STP carries a byte stream: a HCI packet may span several STP frames, and
 * one STP frame may contain several HCI packets. Reassemble before VHCI. */
static int h4_receive(struct h4_rx *rx,int fd,const uint8_t *p,size_t n)
{
 while(n) {
  if(!rx->used) {
   rx->need=h4_header(*p,true);rx->header=true;
   if(!rx->need){errno=EPROTO;return -1;}
  }
  size_t take=rx->need-rx->used;
  if(take>n)take=n;
  memcpy(rx->data+rx->used,p,take);rx->used+=take;p+=take;n-=take;
  if(rx->used!=rx->need)continue;
  if(rx->header) {
   rx->need=h4_length(rx->data);rx->header=false;
   if(rx->need>sizeof rx->data){errno=EMSGSIZE;return -1;}
   if(rx->used!=rx->need)continue;
  }
  if(hci_write_record(fd,rx->data,rx->used))return -1;
  rx->used=0;
 }
 return 0;
}
static int create_vhci(const char *path)
{
 struct stat st;
 int fd=open(path,O_RDWR|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
 if(fd<0)return -1;
 if(fstat(fd,&st)||!S_ISCHR(st.st_mode)){close(fd);errno=ENODEV;return -1;}
 /* v5.19 hci_vhci: vendor packet + primary controller opcode. Device
  * creation is synchronous; its four-byte notification is read in service. */
 const uint8_t create[]={0xff,0x00};
 if(hci_write_record(fd,create,sizeof create)){close(fd);return -1;}
 return fd;
}
static void disable_hci(int *fd,const char *reason)
{
 if(*fd>=0){close(*fd);*fd=-1;}
 fprintf(stderr,"BT HCI bridge unavailable: %s; WMT/WLAN service retained\n",reason);
}

/* One outstanding STP payload. Retransmit the identical payload with the
 * SAME STP sequence, which the chip de-duplicates; never manufacture a new
 * HCI command or replay it under a new sequence. Bounds and CRC errors in
 * UART end the service, removing the HCI controller instead of losing data.
 * VHCI-specific failures only remove BT; they must not terminate Wi-Fi. */
static bool service_loop(struct link *l,int *vhci,const char *ready,uint32_t rev)
{
 struct frame f;struct h4_rx h4={0};uint8_t pending[MAX_FRAME];
 size_t pending_len=0;unsigned retries=0;int64_t deadline=0;
 bool vhci_created=false;
 while(!service_stop) {
  struct pollfd pf[2]={{.fd=l->fd,.events=POLLIN},
                       {.fd=*vhci,.events=pending_len?0:POLLIN}};
  int wait=500;
  if(pending_len) {
   int64_t left=deadline-now_ms();
   if(left<=0) {
    if(retries++>=STP_RETRIES){errno=ETIMEDOUT;fail("STP runtime ACK retries exhausted");}
    /* Vendor STP timeout path first resets an incomplete peer parser. */
    uint8_t resync[4]={0x7f,0x7f,0x7f,0x7f};
    io_exact(l->fd,resync,sizeof resync,true,now_ms()+TIMEOUT_MS);
    send_frame(l,BT,pending,pending_len,now_ms()+TIMEOUT_MS);
    deadline=now_ms()+STP_ACK_MS;continue;
   }
   if(left<wait)wait=(int)left;
  }
  int rc=poll(pf,2,wait);
  if(rc<0&&errno==EINTR)continue;
  if(rc<0)fail("STP runtime poll");
  if(service_stop)break;
  if(pf[0].revents&(POLLERR|POLLNVAL|POLLHUP)){errno=EIO;fail("STP runtime UART lost");}
  if(pf[0].revents&POLLIN) {
   receive_frame(l,&f,now_ms()+TIMEOUT_MS);
   if(consume_firmware_message(&f))goto hci_events;
   if(pending_len&&f.ack==l->txseq) {
    pending_len=0;l->txseq=(uint8_t)((l->txseq+1)&7);retries=0;
   } else check(f.ack==((l->txseq+7)&7),"STP runtime ACK outside current window");
   if(f.nak) {
    check(!f.len,"STP runtime NAK with payload");
    if(pending_len)deadline=now_ms();
    goto hci_events;
   }
   if(!f.len)goto hci_events;
   if(f.seq!=l->rxnext) {
    /* A duplicate or missing RX frame never reaches Linux twice. */
    send_ack(l,now_ms()+TIMEOUT_MS);goto hci_events;
   }
   if(f.type==BT&&*vhci>=0&&h4_receive(&h4,*vhci,f.data,f.len)) {
    disable_hci(vhci,"invalid HCI stream or VHCI write failed");h4.used=0;
    if(ready)publish_ready(ready,rev,"unavailable");
   }
   /* Ordinary WMT payload is ACKed, but no sleep command is sent. */
   l->ack=f.seq;l->rxnext=(uint8_t)((f.seq+1)&7);
   send_ack(l,now_ms()+TIMEOUT_MS);
  }
hci_events:
  /* At most one UART frame and one ready VHCI record per poll; firmware log
   * or ACK traffic must not starve host commands when TX has no pending ACK. */
  if(*vhci>=0&&(pf[1].revents&(POLLERR|POLLNVAL|POLLHUP))) {
   disable_hci(vhci,"Linux endpoint closed");
   if(ready)publish_ready(ready,rev,"unavailable");
  }
  if(*vhci>=0&&!pending_len&&(pf[1].revents&POLLIN)) {
   uint8_t b[MAX_FRAME+1];ssize_t n=read(*vhci,b,sizeof b);
   if(n<0&&(errno==EINTR||errno==EAGAIN))continue;
   if(n==4&&b[0]==0xff&&b[1]==0&&!vhci_created) {
    char name[32];snprintf(name,sizeof name,"hci%u",(unsigned)b[2]|(unsigned)b[3]<<8);
    vhci_created=true;
    printf("BT HCI bridge registered %s; replies come from MT6620 UART; pairing not tested\n",name);fflush(stdout);
    if(ready)publish_ready(ready,rev,name);
    continue;
   }
   if(n<=0||!h4_record_ok(b,(size_t)n,false)) {
    disable_hci(vhci,"invalid Linux HCI record");
    if(ready)publish_ready(ready,rev,"unavailable");
    continue;
   }
   memcpy(pending,b,(size_t)n);pending_len=(size_t)n;retries=0;
   send_frame(l,BT,pending,pending_len,now_ms()+TIMEOUT_MS);
   deadline=now_ms()+STP_ACK_MS;
  }
 }
 return pending_len!=0;
}
#endif
