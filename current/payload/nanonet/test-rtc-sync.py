#!/usr/bin/env python3
"""Exercise RTC UTC persistence with a fake ioctl device, never host RTC."""
import os
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SOURCE = r'''
#define _GNU_SOURCE
#include <assert.h>
#include <stdlib.h>
#include "rtc-sync.h"
struct device {struct rtc_time initial,written,after;int reads,writes,read_fail,set_fail;};
static struct rtc_time at(time_t epoch){
 struct tm date;assert(gmtime_r(&epoch,&date));
 return (struct rtc_time){.tm_year=date.tm_year,.tm_mon=date.tm_mon,.tm_mday=date.tm_mday,
  .tm_hour=date.tm_hour,.tm_min=date.tm_min,.tm_sec=date.tm_sec};
}
static int fake(void *context,unsigned long request,struct rtc_time *value){
 struct device *device=context;
 if(request==RTC_SET_TIME){device->writes++;device->written=*value;return device->set_fail?-1:0;}
 assert(request==RTC_RD_TIME);device->reads++;
 if(device->read_fail==device->reads)return -1;
 *value=device->reads==1?device->initial:device->after;return 0;
}
int main(void){
 struct tm date={.tm_year=126,.tm_mon=11,.tm_mday=15,.tm_hour=4,.tm_min=30,.tm_sec=12};
 time_t now=timegm(&date);assert(now>0);
 setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3",1);tzset();
 struct device d={.initial=at(now-1)};
 assert(pd10_rtc_store_utc(now,fake,&d)==PD10_RTC_ALREADY_CURRENT);
 assert(d.reads==1&&d.writes==0);
 d=(struct device){.initial=at(now-119),.after=at(now+1)};
 assert(pd10_rtc_store_utc(now,fake,&d)==PD10_RTC_SAVED);
 assert(d.reads==2&&d.writes==1&&d.written.tm_hour==4&&d.written.tm_min==30);
 d=(struct device){.read_fail=1,.after=at(now)};
 assert(pd10_rtc_store_utc(now,fake,&d)==PD10_RTC_SAVED&&d.writes==1);
 d=(struct device){.initial=at(now-30),.set_fail=1,.after=at(now)};
 assert(pd10_rtc_store_utc(now,fake,&d)==PD10_RTC_SYNC_FAILED&&d.reads==1);
 d=(struct device){.initial=at(now-30),.read_fail=2,.after=at(now)};
 assert(pd10_rtc_store_utc(now,fake,&d)==PD10_RTC_SYNC_FAILED&&d.writes==1);
 d=(struct device){.initial=at(now-30),.after=at(now+11)};
 assert(pd10_rtc_store_utc(now,fake,&d)==PD10_RTC_SYNC_FAILED);
 struct rtc_time invalid={.tm_year=126,.tm_mon=1,.tm_mday=30};
 time_t epoch;assert(!pd10_rtc_epoch(&invalid,&epoch));
 date=(struct tm){.tm_year=126,.tm_mon=2,.tm_mday=2};now=timegm(&date);
 d=(struct device){.initial=invalid,.after=invalid};
 assert(pd10_rtc_store_utc(now,fake,&d)==PD10_RTC_SYNC_FAILED&&d.writes==1);
 d=(struct device){0};
 assert(pd10_rtc_store_utc((time_t)0,fake,&d)==PD10_RTC_SYNC_FAILED);
 assert(d.reads==0&&d.writes==0);
 return 0;
}
'''
with tempfile.TemporaryDirectory() as temporary:
    directory = Path(temporary)
    source, binary = directory / "rtc.c", directory / "rtc"
    source.write_text(SOURCE)
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(HERE), str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("PASS: RTC UTC write/readback, drift, invalid dates and device errors")
