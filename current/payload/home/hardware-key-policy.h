/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_HW_KEY_POLICY_H
#define PD10_HW_KEY_POLICY_H
#include <linux/input.h>
#include <stdint.h>
enum hw_action { HW_NONE, HW_UP, HW_DOWN, HW_TOGGLE, HW_MENU, HW_POWEROFF };
struct hw_key_policy { int power_down, power_long, power_off_sent, suppress; uint64_t power_at, volume_at; };
static inline enum hw_action hw_key_event(struct hw_key_policy *s,unsigned code,int value,uint64_t now)
{
 if(code==KEY_POWER){
  if(value==0){int short_press=s->power_down&&!s->power_long&&!s->suppress;
   int long_press=short_press&&now-s->power_at>=1200;
   s->power_down=s->power_long=s->power_off_sent=s->suppress=0;
   return long_press?HW_MENU:short_press?HW_TOGGLE:HW_NONE;}
  if(value==1&&!s->power_down){s->power_down=1;s->power_at=now;s->power_long=0;s->power_off_sent=0;}
  return HW_NONE;
 }
 if((code==KEY_VOLUMEUP||code==KEY_VOLUMEDOWN)&&(value==1||value==2)){
  if(value==2&&now-s->volume_at<75)return HW_NONE;
  s->volume_at=now;return code==KEY_VOLUMEUP?HW_UP:HW_DOWN;
 }
 return HW_NONE;
}
static inline enum hw_action hw_key_hold(struct hw_key_policy *s,uint64_t now)
{
 if(s->power_down&&!s->suppress){
  if(!s->power_off_sent&&now-s->power_at>=5000){s->power_long=1;s->power_off_sent=1;return HW_POWEROFF;}
  if(!s->power_long&&now-s->power_at>=1200){s->power_long=1;return HW_MENU;}
 }
 return HW_NONE;
}
#define HW_MAX_GAIN 8
static inline int hw_gain_step(int gain,int direction){int n=gain+direction;return n<0?0:n>HW_MAX_GAIN?HW_MAX_GAIN:n;}
#endif
