/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_RTC_SYNC_H
#define PD10_RTC_SYNC_H

#include <errno.h>
#include <linux/rtc.h>
#include <string.h>
#include <time.h>

/* RTC fields use UTC. Reject impossible dates instead of accepting timegm's
 * normalization (for example 30 February becoming a date in March). */
static inline int pd10_rtc_epoch(const struct rtc_time *rtc, time_t *epoch)
{
 struct tm date={0},check;
 if(rtc->tm_year<70||rtc->tm_year>199||rtc->tm_mon<0||rtc->tm_mon>11||
    rtc->tm_mday<1||rtc->tm_mday>31||rtc->tm_hour<0||rtc->tm_hour>23||
    rtc->tm_min<0||rtc->tm_min>59||rtc->tm_sec<0||rtc->tm_sec>59)return 0;
 date.tm_year=rtc->tm_year;date.tm_mon=rtc->tm_mon;date.tm_mday=rtc->tm_mday;
 date.tm_hour=rtc->tm_hour;date.tm_min=rtc->tm_min;date.tm_sec=rtc->tm_sec;
 errno=0;time_t value=timegm(&date);
 if(errno||!gmtime_r(&value,&check)||check.tm_year!=rtc->tm_year||
    check.tm_mon!=rtc->tm_mon||check.tm_mday!=rtc->tm_mday||
    check.tm_hour!=rtc->tm_hour||check.tm_min!=rtc->tm_min||
    check.tm_sec!=rtc->tm_sec)return 0;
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
