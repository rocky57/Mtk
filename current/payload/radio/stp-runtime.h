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
  /* MT6620 advertises LMP_EXTFEATURES / Read Local Extended Features (0x1004)
   * but replies with Unknown HCI Command (-ENOSYS / -38), aborting HCIDEVUP. */
  if(rx->used==15&&rx->data[0]==4&&rx->data[1]==0x0e&&rx->data[2]==0x0c&&
     rx->data[4]==0x03&&rx->data[5]==0x10&&rx->data[6]==0)
   rx->data[14]&=(uint8_t)~0x80;
  else if(rx->used==71&&rx->data[0]==4&&rx->data[1]==0x0e&&rx->data[2]==68&&
          rx->data[4]==0x02&&rx->data[5]==0x10&&rx->data[6]==0)
   rx->data[21]&=(uint8_t)~0x10;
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

static int soft_io_exact(int fd,void *buf,size_t len,bool tx,int64_t deadline)
{
 uint8_t *p=buf;
 while(len){
  int64_t left=deadline-now_ms();
  if(left<=0){errno=ETIMEDOUT;return -1;}
  struct pollfd f={.fd=fd,.events=tx?POLLOUT:POLLIN};
  int rc=poll(&f,1,(int)left);
  if(rc<0&&errno==EINTR)continue;
  if(rc<=0||!(f.revents&f.events)){if(!rc)errno=ETIMEDOUT;return -1;}
  ssize_t n=tx?write(fd,p,len):read(fd,p,len);
  if(n<0&&(errno==EAGAIN||errno==EINTR))continue;
  if(n<=0){if(!n)errno=EIO;return -1;}
  p+=n;len-=(size_t)n;
 }
 return 0;
}
static int soft_send_frame(struct link *l,uint8_t type,const uint8_t *p,size_t n,int64_t end)
{
 uint8_t b[MAX_FRAME+6];
 if(!n||n>MAX_FRAME||type>=7)return -1;
 b[0]=l->full?(uint8_t)(0x80|(l->txseq<<3)|l->ack):0x80;
 b[1]=(uint8_t)((type<<4)|(n>>8)); b[2]=(uint8_t)n;
 b[3]=l->full?(uint8_t)(b[0]+b[1]+b[2]):0;
 memcpy(b+4,p,n);uint16_t c=l->full?crc16(p,n):0;b[4+n]=(uint8_t)c;b[5+n]=(uint8_t)(c>>8);
 return soft_io_exact(l->fd,b,n+6,true,end);
}
static int soft_send_ack(struct link *l,int64_t end)
{
 uint8_t b[4]={(uint8_t)(0x80|l->ack),0,0,(uint8_t)(0x80|l->ack)};
 return soft_io_exact(l->fd,b,sizeof b,true,end);
}
static int soft_recv_frame(struct link *l,struct frame *f,int64_t end)
{
 uint8_t h[4],c[2]; unsigned skip=0;
 do {
  if(soft_io_exact(l->fd,h,1,false,end))return -1;
  if(++skip>64){errno=EPROTO;return -1;}
 } while(h[0]==0x55||h[0]==0x7f);
 if((h[0]&0xc0)!=0x80||soft_io_exact(l->fd,h+1,3,false,end)){errno=EPROTO;return -1;}
 f->type=(h[1]>>4)&7; f->len=((size_t)(h[1]&15)<<8)|h[2];
 f->seq=(h[0]>>3)&7; f->ack=h[0]&7;
 if(f->type>=7){errno=EPROTO;return -1;}
 f->nak=!!(h[1]&0x80); f->firmware=f->type==5||f->type==6;
 if(f->firmware){
  if(f->len>2048){errno=EPROTO;return -1;}
  if(f->type==5&&!f->len)return 0;
  if(soft_io_exact(l->fd,f->data,f->len,false,end)||soft_io_exact(l->fd,c,2,false,end))return -1;
  return 0;
 }
 if(l->full){
  if(h[3]!=(uint8_t)(h[0]+h[1]+h[2])){errno=EPROTO;return -1;}
 } else if(h[0]!=0x80||h[3]!=0||f->nak){errno=EPROTO;return -1;}
 if(!f->len)return (l->full&&f->type==0)?0:-1;
 if(soft_io_exact(l->fd,f->data,f->len,false,end)||soft_io_exact(l->fd,c,2,false,end))return -1;
 if(((uint16_t)c[0]|(uint16_t)c[1]<<8)!=(l->full?crc16(f->data,f->len):0)){errno=EPROTO;return -1;}
 return 0;
}
/* Non-fatal single transaction for optional BT/GPS probes; never exits(1). */
static char soft_last_err[80];
static void soft_set_err(const char *stage,int err,uint8_t txseq,int ack,int type,size_t len)
{
 snprintf(soft_last_err,sizeof soft_last_err,"%s/e%d/tx%u/ack%d/t%d/l%zu",
          stage,err,(unsigned)txseq,ack,type,len);
}
static int soft_exchange_ctx(struct link *l,uint8_t type,const uint8_t *cmd,size_t n,uint8_t *out,size_t expected,int timeout_ms,struct h4_rx *h4,int *vhci,const char *ready,uint32_t rev)
{
 soft_last_err[0]='\0';
 uint8_t sent_seq=l->txseq;
 int64_t end=now_ms()+timeout_ms; bool acked=!l->full,got=false,bad_len=false; struct frame f;
 if(soft_send_frame(l,type,cmd,n,end)){soft_set_err("tx",errno,sent_seq,-1,type,n);return -1;}
 while(!acked||!got){
  if(soft_recv_frame(l,&f,end)){soft_set_err("rx",errno,sent_seq,-1,type,expected);return -1;}
  if(f.firmware){
   if(f.type==5){soft_set_err("fw5",EIO,sent_seq,-1,f.type,f.len);return -1;}
   continue;
  }
  if(f.nak){soft_set_err("nak",EPROTO,sent_seq,(int)f.ack,f.type,f.len);return -1;}
  if(l->full){
   if(!acked){
    if(f.ack==sent_seq){acked=true;l->txseq=(uint8_t)((sent_seq+1)&7);}
    else if(f.ack!=((sent_seq+7)&7)){soft_set_err("ack",EPROTO,sent_seq,(int)f.ack,f.type,f.len);return -1;}
   } else if(f.ack!=sent_seq){
    soft_set_err("ack2",EPROTO,sent_seq,(int)f.ack,f.type,f.len);return -1;
   }
   if(!f.len)continue;
   if(f.seq==l->rxnext){
    l->ack=f.seq;l->rxnext=(uint8_t)((f.seq+1)&7);
    if(soft_send_ack(l,end)){soft_set_err("sack",errno,sent_seq,(int)f.ack,f.type,f.len);return -1;}
   } else if(f.seq==l->ack){
    if(soft_send_ack(l,end)){soft_set_err("dack",errno,sent_seq,(int)f.ack,f.type,f.len);return -1;}
    continue;
   } else {soft_set_err("seq",EPROTO,sent_seq,(int)f.seq,f.type,f.len);return -1;}
  }
  if(f.type==BT){
   if(!l->discard_bt&&h4&&vhci&&*vhci>=0&&h4_receive(h4,*vhci,f.data,f.len)){
    disable_hci(vhci,"invalid HCI stream or VHCI write failed");h4->used=0;
    if(ready)publish_ready(ready,rev,"unavailable");
   }
   if(type!=BT)continue;
  }
  if(f.type!=type||got){
   if(!got)soft_set_err("mis",EPROTO,sent_seq,(int)f.ack,f.type,f.len);
   continue;
  }
  if(f.len!=expected){
   soft_set_err("len",EPROTO,sent_seq,f.len>=5?(int)f.data[4]:(int)f.ack,f.type,f.len);
   bad_len=true;got=true;continue;
  }
  memcpy(out,f.data,f.len);got=true;
 }
 return bad_len?-1:0;
}
static int soft_exchange(struct link *l,uint8_t type,const uint8_t *cmd,size_t n,uint8_t *out,size_t expected,int timeout_ms)
{
 return soft_exchange_ctx(l,type,cmd,n,out,expected,timeout_ms,NULL,NULL,NULL,0);
}
/* Reassemble H4 Event across 1+ STP BT frames without killing WLAN on failure. */
static bool soft_bt_hci_reset(struct link *l,const uint8_t *cmd,size_t n,const uint8_t *expect,size_t k,int timeout_ms)
{
 uint8_t sent_seq=l->txseq;
 int64_t end=now_ms()+timeout_ms; bool acked=!l->full,got=false; struct frame f;
 uint8_t buf[64]; size_t used=0;
 if(soft_send_frame(l,BT,cmd,n,end))return false;
 while(!acked||!got){
  if(soft_recv_frame(l,&f,end))return false;
  if(f.firmware){
   if(f.type==5)return false;
   continue;
  }
  if(f.nak)return false;
  if(l->full){
   if(!acked){
    if(f.ack==sent_seq){acked=true;l->txseq=(uint8_t)((sent_seq+1)&7);}
    else if(f.ack!=((sent_seq+7)&7))return false;
   } else if(f.ack!=sent_seq)return false;
   if(!f.len)continue;
   if(f.seq==l->rxnext){
    l->ack=f.seq;l->rxnext=(uint8_t)((f.seq+1)&7);
    if(soft_send_ack(l,end))return false;
   } else if(f.seq==l->ack){
    if(soft_send_ack(l,end))return false;
    continue;
   } else return false;
  }
  if(f.type==BT&&!got){
   size_t take=f.len;
   if(used+take>sizeof buf)take=sizeof buf-used;
   if(take){memcpy(buf+used,f.data,take);used+=take;}
   if(used>=k){
    if(memcmp(buf,expect,k)!=0)return false;
    got=true;
   }
  }
 }
 return true;
}
struct gps_ctx { struct h4_rx *h4; int *vhci; const char *ready; uint32_t rev; };
struct gps_rx_cap { unsigned frames,bytes,other_n,fw6_n,tmask; uint8_t head[32]; size_t head_len; };
static void gps_record_frame(struct gps_ctx *ctx,struct gps_rx_cap *cap,const struct frame *f)
{
 if(cap&&f->type<8)cap->tmask|=(1U<<f->type);
 if(f->type==BT&&ctx&&ctx->h4&&ctx->vhci&&*ctx->vhci>=0){
  if(h4_receive(ctx->h4,*ctx->vhci,f->data,f->len)){
   disable_hci(ctx->vhci,"invalid HCI stream or VHCI write failed");ctx->h4->used=0;
   if(ctx->ready)publish_ready(ctx->ready,ctx->rev,"unavailable");
  }
 } else if(f->type==GPS&&cap){
  cap->frames++;cap->bytes+=(unsigned)f->len;
  if(cap->head_len<sizeof cap->head){
   size_t copy=f->len;
   if(copy>sizeof cap->head-cap->head_len)copy=sizeof cap->head-cap->head_len;
   memcpy(cap->head+cap->head_len,f->data,copy);cap->head_len+=copy;
  }
 } else if(f->type==6&&cap){
  cap->fw6_n++;
 } else if(f->type!=BT&&cap){
  cap->other_n++;
  if(!cap->frames&&cap->head_len<sizeof cap->head){
   size_t copy=f->len;
   if(copy>sizeof cap->head-cap->head_len)copy=sizeof cap->head-cap->head_len;
   memcpy(cap->head+cap->head_len,f->data,copy);cap->head_len+=copy;
  }
 }
}
static int gps_func_ctrl_soft(struct link *l,bool on,struct gps_ctx *ctx)
{
 const uint8_t cmd[]={1,6,2,0,2,on?1:0}; uint8_t evt[5];
 if(soft_exchange_ctx(l,WMT,cmd,sizeof cmd,evt,sizeof evt,1500,ctx?ctx->h4:NULL,ctx?ctx->vhci:NULL,ctx?ctx->ready:NULL,ctx?ctx->rev:0))return -1;
 if(evt[0]!=2||evt[1]!=6)return -2;
 return (int)evt[4];
}
static int gps_write_reg_soft(struct link *l,uint32_t addr,uint32_t val,uint32_t mask,struct gps_ctx *ctx)
{
 /* Stock mtk_stp_wmt.ko wmt_core_reg_rw_raw: cmd[4]=1 for write, 2 for read. */
 uint8_t cmd[20]={1,8,16,0,1,1,0,1},evt[8];
 put32(cmd+8,addr);put32(cmd+12,val);put32(cmd+16,mask);
 if(soft_exchange_ctx(l,WMT,cmd,sizeof cmd,evt,sizeof evt,1500,ctx?ctx->h4:NULL,ctx?ctx->vhci:NULL,ctx?ctx->ready:NULL,ctx?ctx->rev:0))return -1;
 if(evt[0]!=2||evt[1]!=8)return -2;
 return (int)evt[4];
}
static int gps_read_reg_soft(struct link *l,uint32_t addr,uint32_t *val,struct gps_ctx *ctx)
{
 uint8_t cmd[20]={1,8,16,0,2,1,0,1},evt[16];
 put32(cmd+8,addr);put32(cmd+16,0xffff);
 if(soft_exchange_ctx(l,WMT,cmd,sizeof cmd,evt,sizeof evt,1500,ctx?ctx->h4:NULL,ctx?ctx->vhci:NULL,ctx?ctx->ready:NULL,ctx?ctx->rev:0))return -1;
 if(evt[0]!=2||evt[1]!=8||get32(evt+8)!=addr)return -2;
 if(val)*val=get32(evt+12)&0xffff;
 return (int)evt[4];
}
static void gps_listen_soft(struct link *l,int listen_ms,struct gps_ctx *ctx,struct gps_rx_cap *cap)
{
 int64_t end=now_ms()+listen_ms;
 while(now_ms()<end){
  int64_t left=end-now_ms();
  if(left<=0)break;
  struct pollfd pf={.fd=l->fd,.events=POLLIN};
  int rc=poll(&pf,1,(int)left);
  if(rc<0&&errno==EINTR)continue;
  if(rc<=0||!(pf.revents&POLLIN))break;
  struct frame f;
  if(soft_recv_frame(l,&f,now_ms()+500))break;
  if(f.firmware){if(f.type==5)break;gps_record_frame(ctx,cap,&f);continue;}
  if(!f.len)continue;
  if(l->full){
   if(f.seq==l->rxnext){
    l->ack=f.seq;l->rxnext=(uint8_t)((f.seq+1)&7);
    (void)soft_send_ack(l,now_ms()+500);
   } else if(f.seq==l->ack){
    (void)soft_send_ack(l,now_ms()+500);
    continue;
   } else continue;
  }
  gps_record_frame(ctx,cap,&f);
 }
}
static void gps_fmt_preview(const uint8_t *head,size_t len,char *hex_out,size_t hex_sz,char *asc_out,size_t asc_sz)
{
 size_t hi=0,ai=0;
 if(!len){snprintf(hex_out,hex_sz,"-");snprintf(asc_out,asc_sz,"-");return;}
 for(size_t i=0;i<len&&hi+3<hex_sz;i++)hi+=(size_t)snprintf(hex_out+hi,hex_sz-hi,"%02x",head[i]);
 for(size_t i=0;i<len&&ai+1<asc_sz;i++){
  uint8_t c=head[i];
  asc_out[ai++]=(c>=32&&c<127&&c!=' ')?(char)c:'.';
 }
 asc_out[ai]='\0';
}
static int gps_send_bytes_soft(struct link *l,const uint8_t *buf,size_t len,int timeout_ms,struct gps_ctx *ctx,struct gps_rx_cap *cap)
{
 uint8_t sent_seq=l->txseq;
 int64_t end=now_ms()+timeout_ms;
 if(soft_send_frame(l,GPS,buf,len,end))return -1;
 if(!l->full)return 0;
 struct frame f;
 while(now_ms()<end){
  if(soft_recv_frame(l,&f,end))return -1;
  if(f.firmware){if(f.type==5)return -1;gps_record_frame(ctx,cap,&f);continue;}
  if(f.nak)return -1;
  bool done=(f.ack==sent_seq);
  if(done)l->txseq=(uint8_t)((sent_seq+1)&7);
  else if(f.ack!=((sent_seq+7)&7))return -1;
  if(f.len){
   if(f.seq==l->rxnext){
    l->ack=f.seq;l->rxnext=(uint8_t)((f.seq+1)&7);
    (void)soft_send_ack(l,end);
    gps_record_frame(ctx,cap,&f);
   } else if(f.seq==l->ack){
    (void)soft_send_ack(l,end);
   }
  }
  if(done)return 0;
 }
 return -1;
}
static void gps_probe_matrix(struct link *l,const char *out_path,struct gps_ctx *ctx)
{
 static const uint8_t dsp_bin_ping[]={0x04,0x24,0x09,0x00,0x01,0x00,0x00,0x09,0x0d,0x0a};
 char tmp[1024];
 int n=snprintf(tmp,sizeof tmp,"%s.tmp.%ld",out_path,(long)getpid());
 if(n<=0||(size_t)n>=sizeof tmp)return;
 int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0644);
 if(fd<0)return;
 FILE *fp=fdopen(fd,"w");
 if(!fp){close(fd);unlink(tmp);return;}
 fprintf(fp,"FORMAT=PD10_GPS_PROBE_V1\n");
 const char *names[]={"M0_READ_HW","M1_LONG_LISTEN","M2_SYNC_PMTK","M3_DSP_BIN_PING"};
 uint32_t orig_sync=0x4434;
 for(int i=0;i<4;i++){
  int fon=-1,foff=-1,wrc=0,tx_rc=0,r1=-1,r2=-1;
  struct gps_rx_cap cap={0};
  uint32_t reg_sync=0,reg_hw=0,sync_on=0;
  char err[96]="-";
  if(i==0){
   r2=gps_read_reg_soft(l,0x80000000,&reg_hw,ctx);
   if(r2<0&&soft_last_err[0])snprintf(err,sizeof err,"hw:%s",soft_last_err);
   r1=gps_read_reg_soft(l,0x80050110,&reg_sync,ctx);
   if(r1==0)orig_sync=reg_sync;
   else if(r1<0&&soft_last_err[0])snprintf(err,sizeof err,"sync:%s",soft_last_err);
   fprintf(fp,"NAME=%s r_hw=%d reg_hw=0x%04x r_sync=%d reg_sync=0x%04x err=%s\n",
           names[i],r2,reg_hw,r1,reg_sync,err);
   continue;
  }
  /* Restore clean baseline before each independent functional test. */
  (void)gps_func_ctrl_soft(l,false,ctx);
  (void)gps_write_reg_soft(l,0x80050110,orig_sync&0x7000U,0x7000U,ctx);
  if(i==2||i==3){
   wrc=gps_write_reg_soft(l,0x80050110,0x3000,0x7000,ctx);
   if(wrc<0&&soft_last_err[0])snprintf(err,sizeof err,"wr:%s",soft_last_err);
  }
  if(wrc>=0){
   fon=gps_func_ctrl_soft(l,true,ctx);
   if(fon<0&&soft_last_err[0])snprintf(err,sizeof err,"on:%s",soft_last_err);
   if(i==1&&fon>=0){
    (void)gps_read_reg_soft(l,0x80050110,&sync_on,ctx);
    gps_listen_soft(l,3000,ctx,&cap);
   } else if(i==2&&fon>=0){
    int t1=gps_send_bytes_soft(l,(const uint8_t *)"$PMTK605*31\r\n",13,1000,ctx,&cap);
    int t2=gps_send_bytes_soft(l,(const uint8_t *)"$PMTK817,0*20\r\n",15,1000,ctx,&cap);
    tx_rc=(t1<0)?t1:t2;
    gps_listen_soft(l,2000,ctx,&cap);
   } else if(i==3&&fon>=0){
    int t1=gps_send_bytes_soft(l,dsp_bin_ping,sizeof dsp_bin_ping,1000,ctx,&cap);
    int t2=gps_send_bytes_soft(l,(const uint8_t *)"$PMTK000*32\r\n",13,1000,ctx,&cap);
    tx_rc=(t1<0)?t1:t2;
    gps_listen_soft(l,2000,ctx,&cap);
   }
  }
  foff=gps_func_ctrl_soft(l,false,ctx);
  (void)gps_write_reg_soft(l,0x80050110,orig_sync&0x7000U,0x7000U,ctx);
  char hex[80],asc[40];
  gps_fmt_preview(cap.head,cap.head_len,hex,sizeof hex,asc,sizeof asc);
  if(i==1)
   fprintf(fp,"NAME=%s wr=%d func_on=%d tx_rc=%d rx_frames=%u rx_bytes=%u tmask=0x%x other_n=%u fw6_n=%u sync_on=0x%04x head=%s ascii=%s func_off=%d err=%s\n",
           names[i],wrc,fon,tx_rc,cap.frames,cap.bytes,cap.tmask,cap.other_n,cap.fw6_n,sync_on,hex,asc,foff,err);
  else
   fprintf(fp,"NAME=%s wr=%d func_on=%d tx_rc=%d rx_frames=%u rx_bytes=%u tmask=0x%x other_n=%u fw6_n=%u head=%s ascii=%s func_off=%d err=%s\n",
           names[i],wrc,fon,tx_rc,cap.frames,cap.bytes,cap.tmask,cap.other_n,cap.fw6_n,hex,asc,foff,err);
 }
 if(fflush(fp)||fclose(fp))unlink(tmp);
 else (void)rename(tmp,out_path);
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
 const char *gps_probe=getenv("PD10_GPS_PROBE");
 bool gps_probe_done=!(gps_probe&&gps_probe[0]);
 int64_t gps_arm_at=now_ms()+(*vhci>=0?8000:3000);
 while(!service_stop) {
  if(!gps_probe_done&&!pending_len&&now_ms()>=gps_arm_at){
   struct gps_ctx gctx={.h4=&h4,.vhci=vhci,.ready=ready,.rev=rev};
   gps_probe_done=true;
   gps_probe_matrix(l,gps_probe,&gctx);
  }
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
