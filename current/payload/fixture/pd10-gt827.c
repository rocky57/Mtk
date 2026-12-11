// SPDX-License-Identifier: GPL-2.0-only
/* PD10 Goodix GT827 protocol, not the later GT9xx protocol.
 * Stock kernel tpd_driver_init, tpd_i2c_probe, touch_event_handler.
 * No firmware flashing: only volatile controller configuration when requested. */
#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/gpio/consumer.h>
#include <linux/regulator/consumer.h>
#include <linux/of.h>
#include <linux/delay.h>
#include <linux/version.h>
#define STATUS 0x0f40
#define POINTS 0x0f42
#define CONFIG 0x0f80
struct gt827 {struct i2c_client *c;struct input_dev *input;struct regulator *supply;u32 x,y;s32 cal[6];};
static int command(struct gt827 *t,u16 reg){u8 b[]={reg>>8,reg};int rc=i2c_master_send(t->c,b,2);return rc==2?0:rc<0?rc:-EIO;}
static int read_regs(struct gt827 *t,u16 reg,u8 *b,unsigned int n)
{
 while(n){unsigned int k=min(n,8U);int rc=command(t,reg);if(rc)return rc;rc=i2c_master_recv(t->c,b,k);if(rc!=k)return rc<0?rc:-EIO;reg+=k;b+=k;n-=k;}return 0;
}
static int write_regs(struct gt827 *t,u16 reg,const u8 *b,unsigned int n)
{
 while(n){u8 p[8];unsigned int k=min(n,6U);int rc;p[0]=reg>>8;p[1]=reg;memcpy(p+2,b,k);rc=i2c_master_send(t->c,p,k+2);if(rc!=k+2)return rc<0?rc:-EIO;reg+=k;b+=k;n-=k;}return 0;
}
static irqreturn_t touch_irq(int irq,void *arg)
{
 struct gt827 *t=arg;u8 st,b[25];unsigned int mask=0,i,j=0;int rc;
 rc=command(t,0x0fff);if(rc)goto out;
 rc=read_regs(t,STATUS,&st,1);if(rc||(st&0xc0)!=0x80)goto out;
 mask=st&0x1f;if(mask){rc=read_regs(t,POINTS,b,fls(mask)*5);if(rc)goto out;}
 /* Stock records are packed in active-bit order. Reject a corrupted frame
  * as a whole; do not turn out-of-range data into a false edge press. */
 for(i=0;i<5;i++)if(mask&BIT(i)){
  int x=(b[j]<<8)|b[j+1],y=(b[j+2]<<8)|b[j+3];
  s32 cx=(t->cal[0]*x+t->cal[1]*y+t->cal[2])>>12,cy=(t->cal[3]*x+t->cal[4]*y+t->cal[5])>>12;
  if(cx < -48 || cx > (s32)t->x+48 || cy < -48 || cy > (s32)t->y+48){
   dev_dbg_ratelimited(&t->c->dev,"GT827 rejected frame raw=%d,%d calibrated=%d,%d mask=%x\n",x,y,cx,cy,mask);goto out;
  }
  j+=5;
 }
 j=0;
 for(i=0;i<5;i++){
  bool active=mask&BIT(i);input_mt_slot(t->input,i);input_mt_report_slot_state(t->input,MT_TOOL_FINGER,active);
  if(active){int x=(b[j]<<8)|b[j+1],y=(b[j+2]<<8)|b[j+3];
   s32 cx=(t->cal[0]*x+t->cal[1]*y+t->cal[2])>>12,cy=(t->cal[3]*x+t->cal[4]*y+t->cal[5])>>12;
   input_report_abs(t->input,ABS_MT_POSITION_X,clamp_t(s32,cx,0,t->x));
   input_report_abs(t->input,ABS_MT_POSITION_Y,clamp_t(s32,cy,0,t->y));input_report_abs(t->input,ABS_MT_TOUCH_MAJOR,b[j+4]);j+=5;
  }
 }
 input_mt_sync_frame(t->input);input_sync(t->input);
out:
 if(command(t,0x8000))dev_err_ratelimited(&t->c->dev,"GT827 command exit failed\n");
 return IRQ_HANDLED;
}
static void disable_supply(void *p){regulator_disable(p);}
static int touch_probe(struct i2c_client *c)
{
 struct device *d=&c->dev;struct gt827 *t;struct gpio_desc *reset;int rc;u8 id[2],cfg[112];
 if(!of_machine_is_compatible("yecon,pd10")||c->addr!=0x5d||c->irq<=0)return -ENODEV;
 t=devm_kzalloc(d,sizeof(*t),GFP_KERNEL);if(!t)return -ENOMEM;t->c=c;t->x=1023;t->y=599;
 rc=of_property_read_u32_array(d->of_node,"yecon,calibration",(u32 *)t->cal,6);if(rc)return rc;
 t->supply=devm_regulator_get(d,"vdd");if(IS_ERR(t->supply))return dev_err_probe(d,PTR_ERR(t->supply),"GT827 supply\n");
 rc=regulator_set_voltage(t->supply,3000000,3000000);if(rc)return dev_err_probe(d,rc,"PD10 GT827 VGP2 3.0V request failed\n");
 if(regulator_get_voltage(t->supply)!=3000000)return dev_err_probe(d,-EPERM,"PD10 GT827 wrong VGP2 voltage\n");
 rc=regulator_enable(t->supply);if(rc)return dev_err_probe(d,rc,"PD10 GT827 VGP2 enable failed\n");
 dev_info(d,"PD10 GT827 VGP2 enabled at %d uV\n",regulator_get_voltage(t->supply));
 rc=devm_add_action_or_reset(d,disable_supply,t->supply);if(rc)return rc;
 reset=devm_gpiod_get(d,"reset",GPIOD_OUT_LOW);if(IS_ERR(reset))return dev_err_probe(d,PTR_ERR(reset),"reset GPIO\n");
 msleep(10);gpiod_set_value_cansleep(reset,1);msleep(50);
 rc=command(t,0x0fff);if(rc)return dev_err_probe(d,rc,"PD10 GT827 wake command failed\n");
 rc=read_regs(t,0x0f7e,id,2);if(!rc&&((id[0]==0xff&&id[1]==0xff)||(id[0]==0&&id[1]==0)))rc=-ENODEV;
 if(!rc && of_property_read_bool(d->of_node,"yecon,write-stock-config")) {
  rc=of_property_read_u8_array(d->of_node,"yecon,stock-config",cfg,sizeof(cfg));if(!rc)rc=write_regs(t,CONFIG,cfg,sizeof(cfg));if(!rc)msleep(10);
 }
 {int end=command(t,0x8000);if(!rc)rc=end;}if(rc)return dev_err_probe(d,rc,"PD10 GT827 ID/config/exit failed\n");
 dev_info(d,"GT827 protocol response VID %02x %02x (not a hardware pass)\n",id[0],id[1]);
 t->input=devm_input_allocate_device(d);if(!t->input)return -ENOMEM;
 t->input->name="PD10 Goodix GT827";t->input->id.bustype=BUS_I2C;
 input_set_abs_params(t->input,ABS_MT_POSITION_X,0,t->x,0,0);input_set_abs_params(t->input,ABS_MT_POSITION_Y,0,t->y,0,0);input_set_abs_params(t->input,ABS_MT_TOUCH_MAJOR,0,255,0,0);
 rc=input_mt_init_slots(t->input,5,INPUT_MT_DIRECT|INPUT_MT_DROP_UNUSED);if(rc)return rc;
 rc=input_register_device(t->input);if(rc)return rc;
 rc=devm_request_threaded_irq(d,c->irq,NULL,touch_irq,IRQF_ONESHOT,dev_name(d),t);
 if(rc)return dev_err_probe(d,rc,"PD10 GT827 IRQ registration failed\n");
 dev_info(d,"PD10 GT827 input registered irq=%d; touch events not yet verified\n",c->irq);return 0;
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-gt827"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct i2c_driver drv={.driver={.name="pd10-gt827",.of_match_table=ids},
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,3,0)
 .probe=touch_probe,
#else
 .probe_new=touch_probe,
#endif
};module_i2c_driver(drv);MODULE_LICENSE("GPL");
