/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_RTC_SYNC_H
#define PD10_RTC_SYNC_H

#include <errno.h>
#include <stdint.h>
#include <linux/rtc.h>
#include <string.h>
#include <time.h>

/* RTC fields use UTC. Reject impossible dates instead of accepting timegm's
 * normalization (for example 30 February becoming a date in March). */
static inline int pd10_rtc_epoch(const struct rtc_time *rtc, time_t *epoch)
{
 const int month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
 int year=rtc->tm_year+1900;
 int leap=(year%4==0&&(year%100!=0||year%400==0));
 int64_t days=0,seconds;
 if(rtc->tm_year<70||rtc->tm_year>199||rtc->tm_mon<0||rtc->tm_mon>11||
    rtc->tm_mday<1||rtc->tm_hour<0||rtc->tm_hour>23||
    rtc->tm_min<0||rtc->tm_min>59||rtc->tm_sec<0||rtc->tm_sec>59)return 0;
 if(rtc->tm_mday>month_days[rtc->tm_mon]+(rtc->tm_mon==1&&leap))return 0;
 for(int y=1970;y<year;y++)days+=365+(y%4==0&&(y%100!=0||y%400==0));
 for(int m=0;m<rtc->tm_mon;m++)days+=month_days[m]+(m==1&&leap);
 days+=rtc->tm_mday-1;
 seconds=days*86400+rtc->tm_hour*3600+rtc->tm_min*60+rtc->tm_sec;
 time_t value=(time_t)seconds;
 if((int64_t)value!=seconds)return 0;
 *epoch=value;return 1;
}

typedef int (*pd10_rtc_transfer)(void *,unsigned long,struct rtc_time *);
enum pd10_rtc_sync_result { PD10_RTC_SYNC_FAILED=0,
 PD10_RTC_ALREADY_CURRENT=1,PD10_RTC_SAVED=2 };

/* The NTP parser accepts years 2020..2037, including on 32-bit ARM.
 * Re-use a current RTC, but do not tolerate a two-minute offline alarm error.
 * A successful write is acknowledged only after a valid UTC readback. */
static inline enum pd10_rtc_sync_result pd10_rtc_store_utc(time_t epoch,
 pd10_rtc_transfer transfer,void *context)
{
 struct tm utc;struct rtc_time desired={0},observed={0};time_t previous;
 if(!gmtime_r(&epoch,&utc)||utc.tm_year<120||utc.tm_year>137)
  return PD10_RTC_SYNC_FAILED;
 if(!transfer(context,RTC_RD_TIME,&observed)&&pd10_rtc_epoch(&observed,&previous)){
  double drift=difftime(previous,epoch);
  if(drift>=-2&&drift<=2)return PD10_RTC_ALREADY_CURRENT;
 }
 desired.tm_year=utc.tm_year;desired.tm_mon=utc.tm_mon;desired.tm_mday=utc.tm_mday;
 desired.tm_hour=utc.tm_hour;desired.tm_min=utc.tm_min;desired.tm_sec=utc.tm_sec;
 desired.tm_wday=utc.tm_wday;desired.tm_yday=utc.tm_yday;
 if(transfer(context,RTC_SET_TIME,&desired))return PD10_RTC_SYNC_FAILED;
 memset(&observed,0,sizeof observed);
 if(transfer(context,RTC_RD_TIME,&observed)||!pd10_rtc_epoch(&observed,&previous))
  return PD10_RTC_SYNC_FAILED;
 double drift=difftime(previous,epoch);
 return drift>=-2&&drift<=10?PD10_RTC_SAVED:PD10_RTC_SYNC_FAILED;
}
#endif
