// SPDX-License-Identifier: GPL-2.0-only
/* PD10 read-only board diagnostics. Do not initialize a charger or reset a sensor.
 * I2C adapter independently restricts registers/length and forbids data writes. */
#include <linux/module.h>
#include <linux/version.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/device.h>
#include <linux/bitops.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#include <linux/slab.h>
#include "pd10-i2c-read-policy.h"
static int rd(struct i2c_client *c,u8 reg,u8 *data,u16 len)
{
 struct i2c_msg msg[2]={{.addr=c->addr,.len=1,.buf=&reg},{.addr=c->addr,.flags=I2C_M_RD,.len=len,.buf=data}};
 int rc;
 if(!pd10_aux_read_ok(c->addr,reg,len))return -EPERM;
 rc=i2c_transfer(c->adapter,msg,2);
 return rc==2?0:rc<0?rc:-EIO;
}
struct pd10_chg_diag {
 struct i2c_client *client;
 struct delayed_work work;
 struct mutex lock;
 u8 last[4], seen[4], valid, status;
 bool status_valid;
 unsigned int samples, errors;
};
static void fault_sample(struct work_struct *work)
{
 struct pd10_chg_diag *s=container_of(to_delayed_work(work),struct pd10_chg_diag,work);
 u8 values[4]={0},valid=0,status=0,new_bits=0;unsigned int i;int rc;
 bool status_valid=rd(s->client,0,&status,1)==0,changed=false;
 /* Each read-to-clear byte is preserved even if another byte fails. */
 for(i=0;i<4;i++){rc=rd(s->client,3+i,&values[i],1);if(!rc)valid|=BIT(i);}
 mutex_lock(&s->lock);
 changed=status_valid&&(!s->status_valid||((status^s->status)&0xf0));
 s->status=status;s->status_valid=status_valid;s->valid=valid;s->samples++;
 if(!status_valid||valid!=15)s->errors++;
 for(i=0;i<4;i++)if(valid&BIT(i)){s->last[i]=values[i];new_bits|=values[i]&~s->seen[i];s->seen[i]|=values[i];}
 if(changed||new_bits)dev_info(&s->client->dev,"NCP fault sample %u state=%s%02x valid=%x seen=%02x,%02x,%02x,%02x\n",s->samples,status_valid?"":"INVALID-",status,valid,s->seen[0],s->seen[1],s->seen[2],s->seen[3]);
 mutex_unlock(&s->lock);
 schedule_delayed_work(&s->work,msecs_to_jiffies(5000));
}
static void fault_cancel(void *data)
{
 struct pd10_chg_diag *s=data;cancel_delayed_work_sync(&s->work);
}
static ssize_t faults_show(struct device *d,struct device_attribute *a,char *buf)
{
 struct pd10_chg_diag *s=i2c_get_clientdata(to_i2c_client(d));ssize_t n;
 if(!s)return -ENODEV;
 mutex_lock(&s->lock);
 n=sysfs_emit(buf,"NCP_FAULTS samples=%u errors=%u STATUS_VALID=%u STATUS=%02x VALID_MASK=%x LAST=%02x,%02x,%02x,%02x SEEN=%02x,%02x,%02x,%02x WDTO_SEEN=%u USBTO_SEEN=%u CHGTO_SEEN=%u (latched observed bits; not current battery temperature)\n",s->samples,s->errors,s->status_valid,s->status,s->valid,s->last[0],s->last[1],s->last[2],s->last[3],s->seen[0],s->seen[1],s->seen[2],s->seen[3],!!(s->seen[2]&BIT(3)),!!(s->seen[2]&BIT(2)),!!(s->seen[2]&BIT(1)));
 mutex_unlock(&s->lock);return n;
}
static DEVICE_ATTR_RO(faults);
static struct attribute *fault_attrs[]={&dev_attr_faults.attr,NULL};
static const struct attribute_group fault_group={.attrs=fault_attrs};
static int bma_axis(const u8 *p)
{
 unsigned int v=((unsigned int)p[1]<<2)|(p[0]>>6);
 return v&512?(int)v-1024:(int)v;
}
static ssize_t status_show(struct device *d,struct device_attribute *a,char *buf)
{
 struct i2c_client *c=to_i2c_client(d); int rc;u8 v[11];
 if(c->addr==0x36){
  static const u8 regs[]={0,1,2,0x0f,0x10,7,8,9,0x0e,0x11,0x12};unsigned int i;
  for(i=0;i<ARRAY_SIZE(regs);i++){rc=rd(c,regs[i],v+i,1);if(rc)return sysfs_emit(buf,"NCP1851 register %02x read error=%d (no writes)\n",regs[i],rc);}
  return sysfs_emit(buf,"NCP1851 STATUS=%02x STATE=%u CTRL1=%02x CTRL2=%02x IBAT_SET=%02x MISC_SET=%02x CHG_EN=%u OTG=%u NTC_PRESENT=%u NTC_ENABLE=%u WDT_DISABLED=%u VIN_SNS=%02x VBAT_SNS=%02x TEMP_SNS=%02x VBAT_SET=%02x NTC_SET1=%02x NTC_SET2=%02x (configuration/sense, not measured current)\n",v[0],v[0]>>4,v[1],v[2],v[3],v[4],!!(v[1]&BIT(6)),!!(v[1]&BIT(5)),!!(v[0]&BIT(2)),!!(v[1]&BIT(4)),!!(v[2]&BIT(7)),v[5],v[6],v[7],v[8],v[9],v[10]);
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
 if(c->addr==0x36){
  struct pd10_chg_diag *s=devm_kzalloc(&c->dev,sizeof(*s),GFP_KERNEL);int rc;
  if(!s)return -ENOMEM;
  s->client=c;mutex_init(&s->lock);INIT_DELAYED_WORK(&s->work,fault_sample);i2c_set_clientdata(c,s);
  rc=devm_device_add_group(&c->dev,&grp);if(rc)return rc;
  rc=devm_device_add_group(&c->dev,&fault_group);if(rc)return rc;
  /* devres cleanup must remove attribute before freeing cached data. */
  rc=devm_add_action_or_reset(&c->dev,fault_cancel,s);if(rc)return rc;
  schedule_delayed_work(&s->work,0);return 0;
 }
 return devm_device_add_group(&c->dev,&grp);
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
