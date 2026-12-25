/* SPDX-License-Identifier: GPL-2.0-only */
/* Type-B evdev. Click only on a complete, stable, single-finger gesture. */
#define TOUCH_SLOTS 5
struct touch_filter {
 int slot,id[TOUCH_SLOTS],x[TOUCH_SLOTS],y[TOUCH_SLOTS];
 int finger,tracking,blocked,dropped,ax,ay,sx,sy,samples;
 int64_t start_ms;
 int drag_active,drag_moved,drag_x0,drag_y0,drag_x1,drag_y1;
 int swipe_ready,swipe_x0,swipe_y0,swipe_x1,swipe_y1;
};
static int swipe_x0,swipe_y0;
static struct touch_filter touch_state;
static void tf_reset(struct touch_filter *t){
 memset(t,0,sizeof(*t));t->finger=-1;
 for(int i=0;i<TOUCH_SLOTS;i++)t->id[i]=t->x[i]=t->y[i]=-1;
}
static void tf_resync(struct touch_filter *t,int fd){
 tf_reset(t);struct input_absinfo a;int32_t v[TOUCH_SLOTS+1];
 if(ioctl(fd,EVIOCGABS(ABS_MT_SLOT),&a)==0)t->slot=a.value;
 const int codes[]={ABS_MT_TRACKING_ID,ABS_MT_POSITION_X,ABS_MT_POSITION_Y};
 int *dst[]={t->id,t->x,t->y};
 for(int j=0;j<3;j++){v[0]=codes[j];if(ioctl(fd,EVIOCGMTSLOTS(sizeof(v)),v)==0)for(int i=0;i<TOUCH_SLOTS;i++)dst[j][i]=v[i+1];}
 for(int i=0;i<TOUCH_SLOTS;i++)if(t->id[i]>=0)t->blocked=1;
}
static int tf_frame(struct touch_filter *t,int64_t ms,int *x,int *y){
 int count=0,s=-1;for(int i=0;i<TOUCH_SLOTS;i++)if(t->id[i]>=0){count++;s=i;}
 if(count>1){t->blocked=1;t->finger=-1;t->drag_active=0;t->drag_moved=0;return 0;}
 if(!count){
  int result=0;
  if(!t->blocked&&t->finger>=0&&t->samples){int64_t elapsed=ms-t->start_ms;
   if(elapsed>=35&&elapsed<=5000){*x=t->sx/t->samples;*y=t->sy/t->samples;result=elapsed>=1200?2:1;}}
  else if(t->drag_active&&t->drag_moved&&(ms-t->start_ms)<=2500){
   t->swipe_ready=1;t->swipe_x0=t->drag_x0;t->swipe_y0=t->drag_y0;
   t->swipe_x1=t->drag_x1;t->swipe_y1=t->drag_y1;
  }
  t->blocked=0;t->finger=-1;t->drag_active=0;t->drag_moved=0;return result;
 }
 if(t->blocked){
  if(t->drag_active&&s==t->finger&&t->tracking==t->id[s]){
   int px=t->x[s],py=t->y[s];
   if(px>=0&&px<=4095&&py>=0&&py<=4095){t->drag_x1=px;t->drag_y1=py;}
  }
  return 0;
 }
 int px=t->x[s],py=t->y[s];
 if(px<0||px>4095||py<0||py>4095){if(t->finger>=0){t->blocked=1;t->drag_active=0;}return 0;}
 if(t->finger<0){t->finger=s;t->tracking=t->id[s];t->ax=px;t->ay=py;t->start_ms=ms;t->sx=px;t->sy=py;t->samples=1;t->drag_active=1;t->drag_moved=0;t->drag_x0=t->drag_x1=px;t->drag_y0=t->drag_y1=py;return 0;}
 if(t->finger!=s||t->tracking!=t->id[s]||ms-t->start_ms>5000){t->blocked=1;t->drag_active=0;return 0;}
 t->drag_x1=px;t->drag_y1=py;
 if(abs(px-t->ax)>80||abs(py-t->ay)>80){t->blocked=1;t->drag_moved=1;return 0;}
 if(t->samples<64){t->sx+=px;t->sy+=py;t->samples++;}
 return 0;
}
static int tf_event(struct touch_filter *t,const struct input_event *e,int *x,int *y){
 if(e->type==EV_SYN&&e->code==SYN_DROPPED){t->dropped=1;t->blocked=1;t->finger=-1;t->drag_active=0;t->drag_moved=0;t->swipe_ready=0;return 0;}
 if(t->dropped)return 0;
 if(e->type==EV_ABS){
  if(e->code==ABS_MT_SLOT)t->slot=e->value;
  else if(t->slot>=0&&t->slot<TOUCH_SLOTS){int s=t->slot;
   if(e->code==ABS_MT_TRACKING_ID){if(t->finger==s&&e->value>=0&&e->value!=t->tracking)t->blocked=1;t->id[s]=e->value;}
   else if(e->code==ABS_MT_POSITION_X)t->x[s]=e->value;
   else if(e->code==ABS_MT_POSITION_Y)t->y[s]=e->value;
  }
 }
 if(e->type==EV_SYN&&e->code==SYN_REPORT)return tf_frame(t,(int64_t)e->input_event_sec*1000+e->input_event_usec/1000,x,y);
 return 0;
}
static int touch_action(void){
 if(touch_fd<0)return 0;
 struct input_event e;ssize_t n;
 /* Return immediately after one click; never overwrite it with another click
  * from the same read queue. Remaining events are processed next iteration. */
 for(int i=0;i<256;i++){
  n=read(touch_fd,&e,sizeof(e));
  if(n!=(ssize_t)sizeof(e)){if(n==0||(n<0&&errno!=EAGAIN&&errno!=EINTR)){close(touch_fd);touch_fd=-1;}return 0;}
  if(touch_state.dropped&&e.type==EV_SYN&&e.code==SYN_REPORT){tf_resync(&touch_state,touch_fd);continue;}
  int r=tf_event(&touch_state,&e,&last_x,&last_y);if(r)return r;
  if(touch_state.swipe_ready){touch_state.swipe_ready=0;swipe_x0=touch_state.swipe_x0;swipe_y0=touch_state.swipe_y0;last_x=touch_state.swipe_x1;last_y=touch_state.swipe_y1;return 3;}
 }
 return 0;
}
#ifdef NANO_HOST_TEST
static int tf_test(void){
 struct touch_filter t;int x=-1,y=-1;tf_reset(&t);
 #define F(ms) tf_frame(&t,ms,&x,&y)
 t.id[0]=10;t.x[0]=150;t.y[0]=200;if(F(100))return 1;
 t.x[0]=154;t.y[0]=202;if(F(170))return 2;t.id[0]=-1;if(F(220)!=1||x!=152||y!=201)return 3;
 if(F(230))return 4;
 t.id[0]=11;t.x[0]=150;t.y[0]=200;if(F(300))return 5;t.id[0]=-1;if(F(310))return 6;
 t.id[0]=12;if(F(400))return 7;t.x[0]=500;if(F(500))return 8;t.id[0]=-1;if(F(600))return 9;
 t.id[0]=13;t.x[0]=100;if(F(700))return 10;t.id[1]=14;if(F(800))return 11;t.id[1]=-1;if(F(850))return 12;t.id[0]=-1;if(F(900))return 13;
 t.id[2]=15;t.x[2]=400;t.y[2]=300;if(F(1000))return 14;t.id[2]=-1;if(F(2500)!=2)return 15;
 t.id[0]=16;t.x[0]=150;t.y[0]=200;if(F(3000))return 16;struct input_event drop={.type=EV_SYN,.code=SYN_DROPPED};if(tf_event(&t,&drop,&x,&y)||!t.dropped||!t.blocked)return 17;
 t.id[0]=-1;tf_reset(&t);t.id[0]=17;t.x[0]=1500;t.y[0]=800;if(F(3500))return 22;t.id[0]=-1;if(F(3600)!=1||x!=1500||y!=800)return 23;
 #undef F
 /* Event-level replay: coordinates can be omitted on a second tap at the
  * same location by input core; keep the per-slot values across releases. */
 tf_reset(&t);struct input_event e={0};
 #define E(typ,c,v,ms) (e.type=(typ),e.code=(c),e.value=(v),e.input_event_sec=(ms)/1000,e.input_event_usec=((ms)%1000)*1000,tf_event(&t,&e,&x,&y))
 if(E(EV_ABS,ABS_MT_TRACKING_ID,1,100)||E(EV_ABS,ABS_MT_POSITION_X,240,100)||E(EV_ABS,ABS_MT_POSITION_Y,350,100)||E(EV_SYN,SYN_REPORT,0,100))return 18;
 if(E(EV_ABS,ABS_MT_TRACKING_ID,-1,220)||E(EV_SYN,SYN_REPORT,0,220)!=1||x!=240||y!=350)return 19;
 if(E(EV_ABS,ABS_MT_TRACKING_ID,2,350)||E(EV_SYN,SYN_REPORT,0,350)||E(EV_ABS,ABS_MT_TRACKING_ID,-1,440)||E(EV_SYN,SYN_REPORT,0,440)!=1||x!=240||y!=350)return 20;
 if(E(EV_ABS,ABS_MT_TRACKING_ID,3,500)||E(EV_SYN,SYN_REPORT,0,500)||E(EV_SYN,SYN_DROPPED,0,530)||E(EV_ABS,ABS_MT_TRACKING_ID,-1,550)||E(EV_SYN,SYN_REPORT,0,550))return 21;
 #undef E
 /* Swipe gesture: finger moves > 80 raw units and lifts -> swipe_ready=1 with endpoints. */
 tf_reset(&t);
 t.id[0]=20;t.x[0]=150;t.y[0]=200;if(tf_frame(&t,100,&x,&y))return 24;
 t.x[0]=450;t.y[0]=210;if(tf_frame(&t,250,&x,&y))return 25;
 t.id[0]=-1;if(tf_frame(&t,320,&x,&y)||!t.swipe_ready||t.swipe_x0!=150||t.swipe_x1!=450)return 26;
 return 0;
}
#endif
