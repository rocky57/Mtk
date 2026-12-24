/* SPDX-License-Identifier: GPL-2.0-only */
/* Settings screen and compact touch keyboard. No display server needed. */
static int wifi_screen=0,wifi_edit=0,wifi_field=0,wifi_page=0,wifi_keys=0,wifi_reveal=0;
static struct wifi_credentials wifi_form={.security=W_PSK,.hidden=1};
static char wifi_hint[80];
static const char *key_rows[3][4]={
 {"1234567890","qwertyuiop","asdfghjkl","zxcvbnm"},
 {"1234567890","QWERTYUIOP","ASDFGHJKL","ZXCVBNM"},
 {"!@#$%^&*()","-_=+[]{}\\|",";:'\",.<>?","`~/"}
};
static int hit(int x,int y,int bx,int by,int bw,int bh){return x>=bx&&x<bx+bw&&y>=by&&y<by+bh;}
static void wifi_forget_form(void){wifi_clear(&wifi_form,sizeof(wifi_form));wifi_form.security=W_PSK;wifi_form.hidden=1;wifi_reveal=0;wifi_keys=0;wifi_field=0;}
static void wifi_open_form(const struct wifi_network *n){
 wifi_forget_form();wifi_edit=1;wifi_hint[0]=0;if(n){memcpy(wifi_form.ssid,n->ssid,sizeof(wifi_form.ssid));wifi_form.security=n->security;wifi_form.hidden=0;wifi_field=1;}
}
static void wifi_close_screen(void){wifi_forget_form();wifi_edit=0;wifi_screen=0;wifi_hint[0]=0;}
static void wifi_button(int x,int y,int w,int h,const char *label,int active,int scale){
 uint16_t fill=active?rgb(14,165,233):rgb(15,23,42);
 uint16_t brd=active?rgb(56,189,248):rgb(148,163,184);
 unsigned fa=active?192U:148U,ba=active?235U:72U;
 uint16_t ink=active?rgb(240,249,255):rgb(226,232,240);
 int r=h>=36?12:8;
 bento_glass(x,y,w,h,r,fill,fa,brd,ba);
 const char *p=label;int glyphs=0;while(*p){utf8_next(&p);glyphs++;}
 int tw=glyphs*10*scale;text_clip(x+(w-tw)/2,y+(h-17*scale)/2,label,scale,ink,x+2,y+1,x+w-2,y+h-1);
}
static void wifi_keyboard(void){
 uint16_t white=rgb(231,241,247),bg=rgb(37,60,78);
 for(int row=0;row<4;row++){const char *keys=key_rows[wifi_keys][row];int n=(int)strlen(keys),start=(W-88*n)/2;
  for(int i=0;i<n;i++){int x=start+i*88,y=310+row*46;char s[2]={keys[i],0};rect(x,y,82,41,bg);text(x+31,y+4,s,2,white);}
 }
 wifi_button(32,501,138,47,wifi_keys==1?"SHIFT ON":"SHIFT",wifi_keys==1,1);
 wifi_button(180,501,124,47,wifi_keys==2?"ABC":"123 / #",wifi_keys==2,1);
 wifi_button(314,501,374,47,"SPACE",0,1);
 wifi_button(698,501,146,47,"BACKSPACE",0,1);
 wifi_button(854,501,138,47,"CLEAR",0,1);
}
static void wifi_keyboard_input(int x,int y){
 char *field=wifi_field?wifi_form.pass:wifi_form.ssid;size_t max=wifi_field?64:32,n=strlen(field);int ch=0;
 if(wifi_field&&wifi_form.security==W_OPEN)return;
 if(y>=310&&y<494){int row=(y-310)/46;const char *keys=key_rows[wifi_keys][row];int len=(int)strlen(keys),start=(W-88*len)/2;
  if(x>=start&&x<start+len*88&&(x-start)%88<82&&(y-310)%46<41)ch=(unsigned char)keys[(x-start)/88];
 }else if(y>=501&&y<548){
  if(x>=32&&x<170){wifi_keys=wifi_keys==1?0:1;return;}
  if(x>=180&&x<304){wifi_keys=wifi_keys==2?0:2;return;}
  if(x>=314&&x<688)ch=' ';
  else if(x>=698&&x<844){if(n)field[n-1]=0;return;}
  else if(x>=854&&x<992){wifi_clear(field,max+1);return;}
 }
 if(ch&&n<max){field[n]=(char)ch;field[n+1]=0;if(wifi_keys==1)wifi_keys=0;}
}
static const char *wifi_sec_text(int s){return s==W_OPEN?"Open":s==W_PSK?"WPA/WPA2": "Not supported";}
static void wifi_render(int preview){
 (void)preview;uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(120,226,188),warn=rgb(243,181,123),dark=rgb(18,34,48),field=rgb(29,48,64);
 bento_sub_bg();rect(0,82,W,H-82,rgb(10,18,32));bento_fill_rr(0,0,W,82,0,rgb(9,14,26),188U);bento_hline(0,82,W,rgb(148,163,184),48U);text(32,19,wifi_edit?"Wi-Fi / Add network":"Wi-Fi settings",2,white);
 text(32,56,wifi_state_text(wifi_data.state),1,wifi_data.state==W_IP?mint:warn);
 wifi_button(850,18,142,48,"BACK",0,2);
 if(!wifi_edit){
  wifi_button(32,94,180,48,"SCAN",1,2);wifi_button(224,94,238,48,"ADD NETWORK",0,1);wifi_button(474,94,190,48,"DISCONNECT",0,1);
  text(690,100,wifi_pid>0?"WORKING...":wifi_data.iface[0]?wifi_data.iface:"No interface",1,muted);
  if(wifi_data.state==W_IP||wifi_data.state==W_LINK){char a[90];snprintf(a,sizeof(a),"%.32s  %s",wifi_data.ssid,wifi_data.ip[0]?wifi_data.ip:"No IP yet");text(32,158,a,1,mint);}
  else text(32,158,wifi_hint[0]?wifi_hint:wifi_data.message,1,muted);
  if(!wifi_data.count){rect(32,202,960,250,dark);text(66,242,wifi_data.state==W_NO_DEVICE?"Wi-Fi driver not available":wifi_data.state==W_NO_SERVICE?"Wi-Fi service not running":"No scan results yet",2,white);
   text(66,300,"You can test the keyboard with ADD NETWORK.",1,muted);text(66,331,"Network names appear only after a real scan.",1,muted);
   text(66,362,"Connection requires a wireless interface and service.",1,muted);
  }else for(int i=0;i<5;i++){int index=wifi_page*5+i;if(index>=wifi_data.count)break;const struct wifi_network *n=&wifi_data.list[index];int y=180+i*60;
   rect(32,y,960,52,field);text(50,y+17,n->ssid,1,white);text(720,y+6,wifi_sec_text(n->security),1,n->security==W_UNSUPPORTED?warn:muted);
   char d[20];snprintf(d,sizeof(d),"%d dBm",n->signal);text(720,y+27,d,1,muted);
   for(int b=0;b<4;b++)rect(916+b*13,y+39-(b+1)*7,8,(b+1)*7,n->signal>=-90+b*12?mint:rgb(58,75,90));
  }
  if(wifi_data.count>5){wifi_button(32,478,132,42,"PREV",0,1);wifi_button(176,478,132,42,"NEXT",0,1);char s[40];snprintf(s,sizeof(s),"Page %d / %d",wifi_page+1,(wifi_data.count+4)/5);text(332,491,s,1,muted);}
  text(32,527,net_url,1,white);text(32,547,net_pin,1,mint);
  text(32,570,wifi_persistent_storage()?"Profiles saved root-only on eMMC; not encrypted.":"RAM-only boot; profile is lost after restart.",1,muted);return;
 }
 text(32,92,"Network name (SSID)",1,muted);rect(32,114,960,44,wifi_field==0?rgb(39,77,83):field);text(47,126,wifi_form.ssid[0]?wifi_form.ssid:"Enter network name",1,wifi_form.ssid[0]?white:muted);
 text(32,166,"Password",1,muted);rect(32,188,730,44,wifi_field==1?rgb(39,77,83):field);
 char secret[65];size_t n=strlen(wifi_form.pass);memset(secret,'*',n);secret[n]=0;
 text(47,200,wifi_form.security==W_OPEN?"No password needed":n?(wifi_reveal?wifi_form.pass:secret):"Enter password",1,n?white:muted);
 wifi_button(774,188,218,44,wifi_reveal?"HIDE PASSWORD":"SHOW PASSWORD",0,1);
 wifi_button(32,244,222,46,wifi_form.security==W_OPEN?"OPEN NETWORK":"WPA / WPA2",0,1);
 wifi_button(266,244,196,46,wifi_form.hidden?"HIDDEN: YES":"HIDDEN: NO",0,1);
 wifi_button(474,244,238,46,"CONNECT",1,2);wifi_button(724,244,268,46,"CANCEL",0,1);
 wifi_keyboard();text(32,570,wifi_hint[0]?wifi_hint:"Tap a field, enter details, then Connect.",1,wifi_hint[0]?warn:muted);
 wifi_clear(secret,sizeof(secret));
}
static void wifi_touch(int x,int y){
 if(hit(x,y,850,18,142,48)){if(wifi_edit){wifi_forget_form();wifi_edit=0;wifi_hint[0]=0;}else wifi_close_screen();return;}
 if(!wifi_edit){
  if(hit(x,y,32,94,180,48)){wifi_page=0;wifi_hint[0]=0;if(!wifi_start(W_SCAN,NULL))snprintf(wifi_hint,sizeof(wifi_hint),"Busy - try again");return;}
  if(hit(x,y,224,94,238,48)){wifi_open_form(NULL);return;}
  if(hit(x,y,474,94,190,48)){if(!wifi_start(W_DISCONNECT,NULL))snprintf(wifi_hint,sizeof(wifi_hint),"Busy - try again");return;}
  if(hit(x,y,32,478,132,42)&&wifi_page>0){wifi_page--;return;}
  if(hit(x,y,176,478,132,42)&&(wifi_page+1)*5<wifi_data.count){wifi_page++;return;}
  if(x>=32&&x<992&&y>=180&&y<480){int index=wifi_page*5+(y-180)/60;if((y-180)%60<52&&index<wifi_data.count){if(wifi_data.list[index].security==W_UNSUPPORTED)snprintf(wifi_hint,sizeof(wifi_hint),"Security not supported in this build");else wifi_open_form(&wifi_data.list[index]);}}return;
 }
 if(hit(x,y,32,114,960,44)){wifi_field=0;return;}
 if(hit(x,y,32,188,730,44)){wifi_field=1;return;}
 if(hit(x,y,774,188,218,44)){wifi_reveal=!wifi_reveal;return;}
 if(hit(x,y,32,244,222,46)){wifi_form.security=wifi_form.security==W_OPEN?W_PSK:W_OPEN;if(wifi_form.security==W_OPEN)wifi_clear(wifi_form.pass,sizeof(wifi_form.pass));return;}
 if(hit(x,y,266,244,196,46)){wifi_form.hidden=!wifi_form.hidden;return;}
 if(hit(x,y,724,244,268,46)){wifi_forget_form();wifi_edit=0;wifi_hint[0]=0;return;}
 if(hit(x,y,474,244,238,46)){
  if(!wifi_form.ssid[0])snprintf(wifi_hint,sizeof(wifi_hint),"Enter a network name first");
  else if(wifi_form.security==W_PSK&&!wifi_psk_valid(wifi_form.pass))snprintf(wifi_hint,sizeof(wifi_hint),"Password: 8-63 ASCII chars or 64 hex digits");
  else if(wifi_data.state==W_NO_DEVICE||wifi_data.state==W_NO_SERVICE)snprintf(wifi_hint,sizeof(wifi_hint),"Wi-Fi driver/service missing - cannot connect yet");
  else if(!wifi_start(W_CONNECT,&wifi_form))snprintf(wifi_hint,sizeof(wifi_hint),"Busy - try again");
  else {wifi_forget_form();wifi_edit=0;wifi_hint[0]=0;}return;
 }
 wifi_keyboard_input(x,y);wifi_hint[0]=0;
}
static int wifi_keyboard_selftest(void){
 wifi_open_form(NULL);wifi_keyboard_input(80,316); /* digit 1 */
 wifi_keyboard_input(40,515); /* shift */
 wifi_keyboard_input(85,362); /* capital Q */
 wifi_keyboard_input(85,362); /* lowercase q */
 wifi_keyboard_input(210,515); /* symbols */
 wifi_keyboard_input(85,316); /* ! */
 if(strcmp(wifi_form.ssid,"1Qq!"))return 1;
 wifi_keyboard_input(740,515);if(strcmp(wifi_form.ssid,"1Qq"))return 2;
 wifi_field=1;wifi_keyboard_input(210,515); /* abc */
 for(int i=0;i<70;i++)wifi_keyboard_input(85,316);
 if(strlen(wifi_form.pass)!=64||!wifi_psk_valid(wifi_form.pass))return 3;
 wifi_keyboard_input(900,515);if(wifi_form.pass[0]||wifi_psk_valid(wifi_form.pass))return 4;
 wifi_forget_form();if(wifi_form.ssid[0]||wifi_form.pass[0]||wifi_reveal)return 5;
 return 0;
}
