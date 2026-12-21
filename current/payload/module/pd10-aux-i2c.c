// SPDX-License-Identifier: GPL-2.0-only
/* PD10 board diagnostics and optional BMA250 wake/read/restore.
 * The charger remains strictly read-only; adapter validates sensor mode changes. */
#include <linux/module.h>
#include <linux/version.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/device.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#include <linux/iio/iio.h>
#include <linux/power_supply.h>
#include "pd10-i2c-read-policy.h"
#include "pd10-ncp1851-health.h"
static bool charger_manage;
module_param(charger_manage,bool,0400);
MODULE_PARM_DESC(charger_manage,"Keep stock PD10 NCP1851 charging profile and kick 32s watchdog");
static int rd(struct i2c_client *c,u8 reg,u8 *data,u16 len)
{
 struct i2c_msg msg[2]={{.addr=c->addr,.len=1,.buf=&reg},{.addr=c->addr,.flags=I2C_M_RD,.len=len,.buf=data}};
 int rc;
 if(!pd10_aux_read_ok(c->addr,reg,len))return -EPERM;
 rc=i2c_transfer(c->adapter,msg,2);
 return rc==2?0:rc<0?rc:-EIO;
}
static int bma_axis(const u8 *p)
{
 unsigned int v=((unsigned int)p[1]<<2)|(p[0]>>6);
 return v&512?(int)v-1024:(int)v;
}
/* BMA250: same 10-bit signed little-endian data and scale table as
 * Linux 5.19 drivers/iio/accel/bma180.c. Use the already-powered sensor,
 * no invented regulator, mount matrix, IRQ or reset. */
struct pd10_bma {struct i2c_client *client;struct mutex lock;bool active;};
static int bma_mode(struct i2c_client *c,u8 power)
{
 u8 data[]={0x11,power};struct i2c_msg m={.addr=c->addr,.len=2,.buf=data};
 u8 check;int rc=i2c_transfer(c->adapter,&m,1);
 if(rc!=1)return rc<0?rc:-EIO;
 rc=rd(c,0x11,&check,1);return rc?rc:check==power?0:-EIO;
}
static int bma_sample(struct pd10_bma *b,u8 *data)
{
 u8 power;int rc,restore,i;bool changed=false;
 mutex_lock(&b->lock);
 rc=rd(b->client,0x11,&power,1);if(rc)goto out;
 if(power&0xc0){
  if(!b->active){if(power&BIT(7)){rc=-EAGAIN;goto out;}}
  else {
   if((power&0xc0)==0xc0){rc=-EIO;goto out;}
   changed=true;rc=bma_mode(b->client,power&~0xc0);if(rc)goto restore_mode;
   usleep_range(10000,15000);
  }
 }
 rc=rd(b->client,2,data,6);
 if(changed){
  /* Slowest bandwidth may take much longer than the initial wake delay. */
  for(i=0;!rc&&i<30&&!((data[0]&data[2]&data[4])&1);i++){
   usleep_range(8000,12000);rc=rd(b->client,2,data,6);
  }
  if(!rc&&!((data[0]&data[2]&data[4])&1))rc=-ETIMEDOUT;
restore_mode:
  restore=bma_mode(b->client,power);
  if(restore){dev_err_ratelimited(&b->client->dev,"BMA250 mode restore failed: %d\n",restore);if(!rc)rc=restore;}
 }
out:mutex_unlock(&b->lock);return rc;
}
static int bma_read_raw(struct iio_dev *indio,const struct iio_chan_spec *chan,int *val,int *val2,long mask)
{
 struct pd10_bma *b=iio_priv(indio);u8 data[6],range;int rc;
 switch(mask){
 case IIO_CHAN_INFO_RAW:
  rc=bma_sample(b,data);if(rc)return rc;
  *val=bma_axis(data+2*chan->scan_index);return IIO_VAL_INT;
 case IIO_CHAN_INFO_SCALE:
  rc=rd(b->client,0x0f,&range,1);if(rc)return rc;
  *val=0;
  switch(range&15){case 3:*val2=38344;break;case 5:*val2=76590;break;case 8:*val2=153180;break;case 12:*val2=306360;break;default:return -EIO;}
  return IIO_VAL_INT_PLUS_MICRO;
 default:return -EINVAL;
 }
}
#define BMA_CHAN(axis,idx) {.type=IIO_ACCEL,.modified=1,.channel2=IIO_MOD_##axis,.info_mask_separate=BIT(IIO_CHAN_INFO_RAW),.info_mask_shared_by_type=BIT(IIO_CHAN_INFO_SCALE),.scan_index=idx,.scan_type={.sign='s',.realbits=10,.storagebits=16,.shift=6,.endianness=IIO_LE}}
static const struct iio_chan_spec bma_channels[]={BMA_CHAN(X,0),BMA_CHAN(Y,1),BMA_CHAN(Z,2)};
static const struct iio_info bma_info={.read_raw=bma_read_raw};
static int register_bma(struct i2c_client *c)
{
 struct iio_dev *indio;struct pd10_bma *b;u8 id;int rc=rd(c,0,&id,1);
 if(rc)return rc;
 if(id!=3)return -ENODEV;
 indio=devm_iio_device_alloc(&c->dev,sizeof(*b));if(!indio)return -ENOMEM;
 b=iio_priv(indio);b->client=c;mutex_init(&b->lock);b->active=of_property_read_bool(c->dev.of_node,"yecon,bma-active");indio->name="pd10-bma250";indio->info=&bma_info;indio->modes=INDIO_DIRECT_MODE;indio->channels=bma_channels;indio->num_channels=ARRAY_SIZE(bma_channels);
 return devm_iio_device_register(&c->dev,indio);
}
/* Charger state and confirmed hard faults; no invented capacity or temperature. */
static enum power_supply_property charger_props[]={POWER_SUPPLY_PROP_STATUS,POWER_SUPPLY_PROP_HEALTH};
static int charger_get(struct power_supply *psy,enum power_supply_property prop,union power_supply_propval *val)
{
 struct i2c_client *c=power_supply_get_drvdata(psy);u8 s,ctrl;int rc;
 if(prop!=POWER_SUPPLY_PROP_STATUS&&prop!=POWER_SUPPLY_PROP_HEALTH)return -EINVAL;
 if(prop==POWER_SUPPLY_PROP_HEALTH){
  u8 vbat,temp;
  rc=rd(c,8,&vbat,1);if(rc)return rc;rc=rd(c,9,&temp,1);if(rc)return rc;
  switch(pd10_ncp1851_health(vbat,temp)){
  case PD10_NCP_OVERVOLTAGE:val->intval=POWER_SUPPLY_HEALTH_OVERVOLTAGE;break;
  case PD10_NCP_OVERHEAT:val->intval=POWER_SUPPLY_HEALTH_OVERHEAT;break;
  default:val->intval=POWER_SUPPLY_HEALTH_UNKNOWN;break;
  }
  return 0;
 }
 rc=rd(c,0,&s,1);if(rc)return rc;rc=rd(c,1,&ctrl,1);if(rc)return rc;
 switch(pd10_ncp1851_status(s,ctrl)){
 case PD10_NCP_STATUS_CHARGING:val->intval=POWER_SUPPLY_STATUS_CHARGING;break;
 case PD10_NCP_STATUS_FULL:val->intval=POWER_SUPPLY_STATUS_FULL;break;
 case PD10_NCP_STATUS_NOT_CHARGING:val->intval=POWER_SUPPLY_STATUS_NOT_CHARGING;break;
 default:val->intval=POWER_SUPPLY_STATUS_UNKNOWN;break;
 }
 return 0;
}
static const struct power_supply_desc charger_desc={.name="pd10-ncp1851",.type=POWER_SUPPLY_TYPE_USB,.properties=charger_props,.num_properties=ARRAY_SIZE(charger_props),.get_property=charger_get};
struct pd10_chg {struct i2c_client *client;struct delayed_work work;};
static int chg_wr(struct i2c_client *c,u8 reg,u8 val)
{
 u8 data[2]={reg,val};
 struct i2c_msg m={.addr=c->addr,.len=2,.buf=data};
 int rc;
 if(!pd10_ncp1851_write_ok(c->addr,reg,val))return -EPERM;
 rc=i2c_transfer(c->adapter,&m,1);
 return rc==1?0:rc<0?rc:-EIO;
}
static void chg_work_fn(struct work_struct *w)
{
 struct pd10_chg *chg=container_of(to_delayed_work(w),struct pd10_chg,work);
 struct i2c_client *c=chg->client;
 u8 vbat=0,temp=0,ctrl2=0,vbat_set=0,ibat=0,misc=0;
 if(rd(c,8,&vbat,1)==0&&rd(c,9,&temp,1)==0){
  if(pd10_ncp1851_health(vbat,temp)!=PD10_NCP_UNKNOWN){
   dev_warn_ratelimited(&c->dev,"NCP1851 hard fault (vbat=%02x temp=%02x); skipping keepalive\n",vbat,temp);
  }else{
   if(rd(c,2,&ctrl2,1)==0&&ctrl2!=0x23U)(void)chg_wr(c,2,0x23U);
   if(rd(c,0x0e,&vbat_set,1)==0&&vbat_set!=0x24U)(void)chg_wr(c,0x0e,0x24U);
   if(rd(c,0x0f,&ibat,1)==0&&ibat!=0x66U)(void)chg_wr(c,0x0f,0x66U);
   if(rd(c,0x10,&misc,1)==0&&misc!=0x77U)(void)chg_wr(c,0x10,0x77U);
   (void)chg_wr(c,1,0x4eU);
  }
 }
 schedule_delayed_work(&chg->work,msecs_to_jiffies(15000));
}
static void chg_work_stop(void *data)
{
 struct pd10_chg *chg=data;
 cancel_delayed_work_sync(&chg->work);
}
static int register_charger(struct i2c_client *c)
{
 struct power_supply_config cfg={.drv_data=c,.of_node=c->dev.of_node};
 struct power_supply *s=devm_power_supply_register(&c->dev,&charger_desc,&cfg);
 if(IS_ERR(s))return PTR_ERR(s);
 if(charger_manage){
  struct pd10_chg *chg=devm_kzalloc(&c->dev,sizeof(*chg),GFP_KERNEL);
  if(!chg)return -ENOMEM;
  chg->client=c;
  INIT_DELAYED_WORK(&chg->work,chg_work_fn);
  if(devm_add_action_or_reset(&c->dev,chg_work_stop,chg)==0)
   schedule_delayed_work(&chg->work,0);
 }
 return 0;
}
static ssize_t status_show(struct device *d,struct device_attribute *a,char *buf)
{
 struct i2c_client *c=to_i2c_client(d); int rc;u8 v[9];
 if(c->addr==0x36){
  static const u8 regs[]={0,1,2,0x0e,0x0f,0x10,7,8,9};unsigned int i;
  for(i=0;i<ARRAY_SIZE(regs);i++){rc=rd(c,regs[i],v+i,1);if(rc)return sysfs_emit(buf,"NCP1851 register %02x read error=%d (no writes)\n",regs[i],rc);}
  return sysfs_emit(buf,"NCP1851 STATUS=%02x STATE=%u CTRL1=%02x CTRL2=%02x VBAT_SET=%02x IBAT_SET=%02x MISC_SET=%02x CHG_EN=%u OTG=%u NTC_PRESENT=%u NTC_ENABLE=%u WDT_DISABLED=%u VIN_SNS=%02x VBAT_SNS=%02x TEMP_SNS=%02x (configuration/sense, not measured current)\n",v[0],v[0]>>4,v[1],v[2],v[3],v[4],v[5],!!(v[1]&BIT(6)),!!(v[1]&BIT(5)),!!(v[0]&BIT(2)),!!(v[1]&BIT(4)),!!(v[2]&BIT(7)),v[6],v[7],v[8]);
 }
 if(c->addr==0x18){
  u8 id,power,range;
  rc=rd(c,0,&id,1);if(rc)return sysfs_emit(buf,"BMA250 ID read error=%d\n",rc);
  if(id!=3)return sysfs_emit(buf,"BMA250 unexpected ID=%02x (no configuration changed)\n",id);
  rc=rd(c,0x11,&power,1);if(rc)return sysfs_emit(buf,"BMA250 POWER read error=%d\n",rc);
  rc=rd(c,0x0f,&range,1);if(rc)return sysfs_emit(buf,"BMA250 RANGE read error=%d\n",rc);
  if(power&BIT(7))return sysfs_emit(buf,"BMA250 ID=03 POWER=%02x RANGE=%02x suspended; no wakeup requested\n",power,range);
  rc=rd(c,2,v,6);if(rc)return sysfs_emit(buf,"BMA250 data read error=%d\n",rc);
  return sysfs_emit(buf,"BMA250 ID=03 POWER=%02x RANGE=%02x X=%d Y=%d Z=%d FRESH=%u%u%u (raw, orientation uncalibrated)\n",power,range,bma_axis(v),bma_axis(v+2),bma_axis(v+4),!!(v[0]&1),!!(v[2]&1),!!(v[4]&1));
 }
 return -ENODEV;
}
static DEVICE_ATTR_RO(status);
static struct attribute *attrs[]={&dev_attr_status.attr,NULL};
static const struct attribute_group grp={.attrs=attrs};
static int probe_common(struct i2c_client *c)
{
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 if(!(c->addr==0x36||c->addr==0x18))return -ENODEV;
 {
  int rc=devm_device_add_group(&c->dev,&grp);if(rc)return rc;
  rc=c->addr==0x18?register_bma(c):register_charger(c);
  if(rc)dev_warn(&c->dev,"Native IIO/power_supply registration failed: %d\n",rc);
  return 0;
 }
}
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,3,0)
static int probe(struct i2c_client *c){return probe_common(c);}
#else
static int probe(struct i2c_client *c,const struct i2c_device_id *id){return probe_common(c);}
#endif
static const struct of_device_id ids[]={{.compatible="yecon,pd10-ncp1851-ro"},{.compatible="yecon,pd10-bma250-ro"},{}};
MODULE_DEVICE_TABLE(of,ids);
static const struct i2c_device_id i2cids[]={{"pd10-ncp1851-ro",0},{"pd10-bma250-ro",0},{}};
MODULE_DEVICE_TABLE(i2c,i2cids);
static struct i2c_driver drv={.driver={.name="pd10-aux-i2c",.of_match_table=ids},.probe=probe,.id_table=i2cids};
module_i2c_driver(drv);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("PD10 read-only NCP1851 and BMA250 diagnostics");
