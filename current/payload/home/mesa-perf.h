#include <stdarg.h>
/* SPDX-License-Identifier: GPL-2.0-only */
/* Parent only. One sample outstanding, counted after the verified PRIME flip. */
enum { M12_WARM = 5, M12_SAMPLES = 30, M12_PERIOD = M12_WARM + M12_SAMPLES };
static const char *const m12_names[] = {"CLEAR","RECT","TEXTURE","STATIC_HOME","BUDDY","SHADE"};
/* Reserve room for build tag and trailer under the 64 KiB SMB limit. */
static char m12_log[63000];
static size_t m12_used;
static void m12_record(const char *fmt,...)
{
 va_list ap;
 va_start(ap,fmt);
 int n=vsnprintf(m12_log+m12_used,sizeof m12_log-m12_used,fmt,ap);
 va_end(ap);
 if(n<0||(size_t)n>=sizeof m12_log-m12_used){
  m12_used=sizeof m12_log-1;
  return;
 }
 m12_used+=(size_t)n;
}

static struct {
 unsigned active, pending, scene, index, expect, frame;
 uint64_t start, last, times[M12_SAMPLES];
 time_t frozen;
} m12;

static void m12_stop(const char *reason)
{
 m12_record("[m12] end=%s frame=%u\n",reason,m12.frame);
 if(m12_used==sizeof m12_log-1)snprintf(m12_log,sizeof m12_log,"[m12] end=OVERFLOW\n");
 sgx_report("performance","%s",m12_log);
 fputs(m12_log,stderr);
 m12.active=m12.pending=0;
}

static void m12_begin(time_t now)
{
 unsigned id=m12.frame;
 memset(&m12,0,sizeof m12);
 m12.frame=id;
 m12.frozen=now;
 m12.active=1;
 m12_used=0;
 m12_record("[m12] begin warmup=%u samples=%u\n",M12_WARM,M12_SAMPLES);
 sgx_report("performance","%s",m12_log);
 fputs(m12_log,stderr);
}

static void m12_confirm(unsigned confirmed,uint64_t now)
{
 if(!m12.pending)return;
 if(confirmed!=m12.expect||now<=m12.start){m12_stop("KMS_ERROR");return;}
 m12.pending=0;
 const char *name=m12_names[m12.scene];
 uint64_t period=now-m12.last;
 m12.last=now;
 const struct sgx_view *v=sgx_shared;
 if(!v||v->perf_id!=m12.frame){m12_stop("STALE");return;}
 /* One row per confirmed flip, then one comma-separated group per submit. */
 m12_record("M12 %u %s %u %u %llu %llu %u %u %d %llu %llu %llu %llu %llu %llu %llu %llu %llu%s\n",
            m12.frame,name,m12.index,confirmed,(unsigned long long)(now-m12.start),
            (unsigned long long)period,v->perf_draws,v->perf_switches,v->gpu_submit_error,
            (unsigned long long)v->ui_prepare_us,(unsigned long long)v->ui_draw_us,
            (unsigned long long)v->ui_finish_swap_us,(unsigned long long)v->gl_us,
            (unsigned long long)v->egl_us,(unsigned long long)v->lock_us,(unsigned long long)v->fd_us,
            (unsigned long long)v->perf_queue_us,(unsigned long long)v->perf_to_queue_us,v->perf_stats);
 if(m12.index>=M12_WARM)m12.times[m12.index-M12_WARM]=period;
 if(++m12.index<M12_PERIOD)return;
 uint64_t sum=0;
 for(unsigned i=0;i<M12_SAMPLES;i++){
  uint64_t v=m12.times[i];
  sum+=v;
  unsigned j=i;
  while(j&&m12.times[j-1]>v){m12.times[j]=m12.times[j-1];j--;}
  m12.times[j]=v;
 }
 m12_record("[m12-summary] scene=%s n=%u median_us=%llu p95_us=%llu fps_x100=%llu\n",
         name,M12_SAMPLES,(unsigned long long)((m12.times[14]+m12.times[15])/2),
         (unsigned long long)m12.times[28],(unsigned long long)(3000000000ULL/(sum?sum:1)));
 m12.index=0;
 if(++m12.scene==sizeof m12_names/sizeof *m12_names)m12_stop("DONE");
}
