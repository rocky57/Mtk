#include <assert.h>
#include <stdio.h>
/* PD10 USB link policy, pure logic. VBUS must be read from MUSB, not inferred from charger presence. */
struct pd10_link_policy { int last, sample, count, ticks, retried, pending, resets; };
enum pd10_link_action { PD10_NONE, PD10_ATTACH, PD10_DETACH, PD10_RETRY_OFF, PD10_RETRY_ON };
static void pd10_link_reset(struct pd10_link_policy *p)
{
 *p=(struct pd10_link_policy){.last=-1,.sample=-1};
}
static enum pd10_link_action pd10_link_step(struct pd10_link_policy *p,int valid,int early,int resets)
{
 if(valid!=p->sample){p->sample=valid;p->count=1;return PD10_NONE;}
 if(p->count<2)p->count++;
 if(p->last!=valid){p->last=valid;p->ticks=0;p->retried=0;p->pending=0;p->resets=resets;return valid?PD10_ATTACH:PD10_DETACH;}
 if(!valid){p->pending=0;return PD10_NONE;}
 if(p->pending){p->pending=0;return PD10_RETRY_ON;}
 if(!early||resets!=p->resets){p->retried=1;return PD10_NONE;}
 if(!p->retried&&++p->ticks>=10){p->retried=1;p->pending=1;return PD10_RETRY_OFF;}
 return PD10_NONE;
}
int main(void){
 struct pd10_link_policy p;pd10_link_reset(&p);
 assert(pd10_link_step(&p,0,1,0)==PD10_NONE);assert(pd10_link_step(&p,0,1,0)==PD10_DETACH);
 assert(pd10_link_step(&p,1,1,0)==PD10_NONE);assert(pd10_link_step(&p,0,1,0)==PD10_NONE);
 assert(pd10_link_step(&p,1,1,0)==PD10_NONE);assert(pd10_link_step(&p,1,1,0)==PD10_ATTACH);
 for(int i=0;i<9;i++)assert(pd10_link_step(&p,1,1,0)==PD10_NONE);
 assert(pd10_link_step(&p,1,1,0)==PD10_RETRY_OFF);assert(pd10_link_step(&p,1,1,0)==PD10_RETRY_ON);
 for(int i=0;i<30;i++)assert(pd10_link_step(&p,1,1,0)==PD10_NONE);
 assert(pd10_link_step(&p,0,1,0)==PD10_NONE);assert(pd10_link_step(&p,0,1,0)==PD10_DETACH);
 assert(pd10_link_step(&p,1,1,0)==PD10_NONE);assert(pd10_link_step(&p,1,1,0)==PD10_ATTACH);
 for(int i=0;i<30;i++)assert(pd10_link_step(&p,1,1,1)==PD10_NONE);
 pd10_link_reset(&p);assert(pd10_link_step(&p,1,0,1)==PD10_NONE);assert(pd10_link_step(&p,1,0,1)==PD10_ATTACH);
 for(int i=0;i<30;i++)assert(pd10_link_step(&p,1,0,1)==PD10_NONE);
 puts("PASS: VBUS debounce, unplug/replug, one retry, no retry after reset or configured");return 0;
}
