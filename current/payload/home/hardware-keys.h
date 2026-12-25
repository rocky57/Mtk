/* SPDX-License-Identifier: GPL-2.0-only */
/* Included by HOME after drawing and UI helpers. No raw PMIC writes. */
#include <sound/asound.h>
#include <sys/wait.h>
#include "hardware-key-policy.h"
#define HW_GAIN_FILE "/etc/pd10-speaker-gain"
#define HW_BL "/sys/class/backlight/pd10-lcd/bl_power"
static struct hw_key_policy hw_keys;
static int hw_key_fd=-1,hw_blanked,hw_menu,hw_gain=-1,hw_restore_done,hw_drop;
static pid_t hw_save_pid;
static int hw_save_pending=-1;
static uint64_t hw_retry,hw_gain_retry,hw_overlay_until;
static unsigned hw_events;
static char hw_hint[96];
static uint64_t hw_msec(struct timespec t){return (uint64_t)t.tv_sec*1000+(unsigned)t.tv_nsec/1000000;}
static void hw_log(const char *action){
 char tmp[]="/run/pd10/.buttons.XXXXXX";int fd=mkstemp(tmp);if(fd<0)return;
 FILE *f=fdopen(fd,"w");if(!f){close(fd);unlink(tmp);return;}
 fprintf(f,"KEYS=%s EVENTS=%u LAST=%s GAIN=%d BACKLIGHT=%s\n",hw_key_fd<0?"waiting":"ready",hw_events,action,hw_gain,hw_blanked?"off":"on");
 if(fclose(f)||rename(tmp,"/run/pd10/buttons.txt"))unlink(tmp);
}
static int hw_open_keys(void){
 for(int i=0;i<32;i++){
  char path[64],name[128]={0};snprintf(path,sizeof path,"/dev/input/event%d",i);
  int fd=open(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);if(fd<0)continue;
  if(ioctl(fd,EVIOCGNAME(sizeof(name)-1),name)>=0&&!strcmp(name,"PD10 MT6575 matrix keypad"))return fd;
  close(fd);
 }
 return -1;
}
static int hw_backlight(int off){
 int fd=open(HW_BL,O_WRONLY|O_CLOEXEC);if(fd<0)return 0;
 const char *v=off?"4\n":"0\n";int ok=write(fd,v,2)==2; if(close(fd))ok=0;
 if(!ok)return 0;
 /* Keep the display recoverable even if a subsequent sysfs read fails. */
 hw_blanked=off;
 fd=open(HW_BL,O_RDONLY|O_CLOEXEC);if(fd<0)return 0;
 char b[16]={0};ssize_t n=read(fd,b,sizeof b-1);close(fd);
 if(n<=0||atoi(b)!=(off?4:0))return 0;
 hw_blanked=off;return 1;
}
/* Use the existing ALSA control, its validated gain range, and readback. */
static int hw_control(int set,int *gain){
 for(unsigned i=0;i<8;i++){
  char path[64];snprintf(path,sizeof path,"/dev/snd/controlC%u",i);
  int fd=open(path,O_RDWR|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW);if(fd<0)continue;
  struct snd_ctl_card_info card={0};
  if(ioctl(fd,SNDRV_CTL_IOCTL_CARD_INFO,&card)<0||strncmp((char*)card.driver,"PD10-native",sizeof card.driver)){close(fd);continue;}
  struct snd_ctl_elem_info info={0};info.id.iface=SNDRV_CTL_ELEM_IFACE_MIXER;
  snprintf((char*)info.id.name,sizeof info.id.name,"Speaker Playback Volume");
  int ok=ioctl(fd,SNDRV_CTL_IOCTL_ELEM_INFO,&info)==0&&info.type==SNDRV_CTL_ELEM_TYPE_INTEGER&&info.count==1&&info.value.integer.min==0&&info.value.integer.max==HW_MAX_GAIN;
  struct snd_ctl_elem_value v={0};v.id=info.id;
  if(ok&&set>=0){v.value.integer.value[0]=set;ok=ioctl(fd,SNDRV_CTL_IOCTL_ELEM_WRITE,&v)>=0;}
  if(ok)ok=ioctl(fd,SNDRV_CTL_IOCTL_ELEM_READ,&v)==0&&v.value.integer.value[0]>=0&&v.value.integer.value[0]<=HW_MAX_GAIN&&(set<0||v.value.integer.value[0]==set);
  if(ok)*gain=(int)v.value.integer.value[0];
  close(fd);return ok;
 }
 return 0;
}
static int hw_saved_gain(void){
 char b[4];int fd=open(HW_GAIN_FILE,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return -1;
 struct stat st;ssize_t n=fstat(fd,&st)==0&&S_ISREG(st.st_mode)?read(fd,b,sizeof b):-1;close(fd);
 return n==2&&b[0]>='0'&&b[0]<='0'+HW_MAX_GAIN&&b[1]=='\n'?b[0]-'0':-1;
}
static int hw_save_gain(int gain){
 char tmp[]="/etc/.pd10-speaker-gain.XXXXXX",b[2]={(char)('0'+gain),'\n'};
 int fd=mkstemp(tmp);if(fd<0)return 0;
 int ok=write(fd,b,2)==2&&fsync(fd)==0;if(close(fd))ok=0;
 if(ok)ok=rename(tmp,HW_GAIN_FILE)==0;
 if(!ok){unlink(tmp);return 0;}
 fd=open("/etc",O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd<0)return 0;
 ok=fsync(fd)==0;close(fd);return ok;
}
static void hw_show(const char *s,uint64_t now){snprintf(hw_hint,sizeof hw_hint,"%s",s);hw_overlay_until=now+1800;}
static void hw_save_start(int gain,uint64_t now){
 pid_t child=fork();
 if(child==0)_exit(hw_save_gain(gain)?0:1);
 if(child<0){hw_show("Blad zapisu glosnosci",now);hw_log("volume-save-failed");return;}
 hw_save_pid=child;
}
static int hw_save_poll(uint64_t now){
 if(hw_save_pid<=0)return 0;
 int status;pid_t result=waitpid(hw_save_pid,&status,WNOHANG);
 if(result==0||(result<0&&errno==EINTR))return 0;
 int saved=result==hw_save_pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0;
 hw_save_pid=0;
 if(!saved){hw_show("Blad zapisu glosnosci",now);hw_log("volume-save-failed");}
 if(hw_save_pending>=0){int next=hw_save_pending;hw_save_pending=-1;hw_save_start(next,now);return 1;}
 return !saved;
}
static void hw_save_request(int gain,uint64_t now){
 if(hw_save_pid>0){hw_save_pending=gain;return;}
 hw_save_start(gain,now);
}
static int hw_alarm(void){return access("/run/pd10/alarm-pcm-priority",F_OK)==0;}
static int hw_act(enum hw_action a,uint64_t now){
 if(a==HW_NONE)return 0;
 hw_events++;
 if(a==HW_UP||a==HW_DOWN){
  if(hw_alarm()){hw_show("Budzik ma pierwszenstwo",now);hw_log("alarm-priority");return 1;}
  int gain=-1,actual=-1;
  if(!hw_control(-1,&gain)){hw_show("Glosnosc niedostepna",now);hw_log("volume-read-failed");return 1;}
  int target=hw_gain_step(gain,a==HW_UP?1:-1);
  if(target!=gain&&!hw_control(target,&actual)){hw_show("Blad regulacji glosnosci",now);hw_log("volume-write-failed");return 1;}
  hw_gain=target;hw_restore_done=1;
  char label[96];snprintf(label,sizeof label,"Glosnosc: %d/%d",target,HW_MAX_GAIN);
  hw_show(label,now);hw_log("volume");if(target!=gain)hw_save_request(target,now);return 1;
 }
 if(a==HW_MENU){
  if(hw_blanked&&!hw_backlight(0)){hw_log("backlight-wake-failed");return 1;}
  hw_menu=1;hw_log("power-menu");return 1;
 }
 if(hw_menu){hw_menu=0;hw_log("power-menu-close");return 1;}
 if(hw_alarm()&&!hw_blanked){hw_show("Budzik ma pierwszenstwo",now);hw_log("alarm-priority");return 1;}
 if(!hw_backlight(!hw_blanked))hw_show("Blad podswietlenia",now);
 hw_log(hw_blanked?"display-off":"display-on");return 1;
}
static int hw_keys_tick(struct timespec t){
 uint64_t now=hw_msec(t);int dirty=hw_save_poll(now);
 if(hw_key_fd<0&&now>=hw_retry){hw_retry=now+3000;hw_key_fd=hw_open_keys();
  if(hw_key_fd>=0){hw_keys=(struct hw_key_policy){0};hw_drop=0;hw_log("input-open");dirty=1;}}
 if(!hw_restore_done&&now>=hw_gain_retry&&!hw_alarm()){
  hw_gain_retry=now+3000;int saved=hw_saved_gain();
  if(hw_control(saved,&hw_gain)){hw_restore_done=1;hw_log(saved<0?"volume-ready":"volume-restored");dirty=1;}}
 if(hw_key_fd>=0){
  struct input_event ev;
  for(int i=0;i<64;i++){
   ssize_t n=read(hw_key_fd,&ev,sizeof ev);
   if(n<0&&(errno==EAGAIN||errno==EINTR))break;
   if(n!=(ssize_t)sizeof ev){close(hw_key_fd);hw_key_fd=-1;hw_keys=(struct hw_key_policy){0};hw_log("input-lost");break;}
   if(ev.type==EV_SYN&&ev.code==SYN_DROPPED){hw_drop=1;hw_keys=(struct hw_key_policy){0};continue;}
   if(hw_drop){if(ev.type==EV_SYN&&ev.code==SYN_REPORT){
    unsigned char keys[(KEY_MAX+8)/8]={0};hw_drop=0;
    if(ioctl(hw_key_fd,EVIOCGKEY(sizeof keys),keys)>=0){
     hw_keys.suppress=!!(keys[KEY_POWER/8]&(1U<<(KEY_POWER%8)));hw_keys.power_down=hw_keys.suppress;
    }else hw_keys.suppress=1;
   }continue;}
   if(ev.type==EV_KEY)dirty|=hw_act(hw_key_event(&hw_keys,ev.code,ev.value,now),now);
  }
  dirty|=hw_act(hw_key_hold(&hw_keys,now),now);
 }
 if(hw_alarm()&&(hw_blanked||hw_menu)){if(hw_blanked)hw_backlight(0);hw_menu=0;dirty=1;}
 if(hw_overlay_until&&now>=hw_overlay_until){hw_overlay_until=0;dirty=1;}
 return dirty;
}
static void hw_keys_render(void){
 if(hw_menu){panel(222,160,580,276,rgb(13,25,38),255);text(250,186,"Zasilanie / ekran",2,rgb(235,246,251));
  text(250,250,"Systemowe wylaczanie niezweryfikowane",1,rgb(157,181,198));
  wifi_button(250,332,250,62,"WYGAS EKRAN",0,1);wifi_button(522,332,250,62,"WROC",0,1);}
 else if(hw_overlay_until){panel(292,460,440,72,rgb(13,25,38),250);text(314,484,hw_hint,1,rgb(235,246,251));}
}
static int hw_keys_touch(int x,int y,int action,uint64_t now){
 if(!hw_menu)return 0;
 if(action==1&&hit(x,y,250,332,250,62)){if(!hw_alarm()&&!hw_backlight(1))hw_show("Blad podswietlenia",now);hw_menu=0;hw_log("menu-display-off");}
 else if(action==1&&hit(x,y,522,332,250,62))hw_menu=0;
 return 1;
}
static void hw_keys_close(void){if(hw_key_fd>=0)close(hw_key_fd);if(hw_blanked)hw_backlight(0);}
