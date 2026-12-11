// SPDX-License-Identifier: GPL-2.0-only
/* PD10 read-only board diagnostics. Do not initialize a charger or reset a sensor.
 * I2C adapter independently restricts registers/length and forbids data writes. */
#include <linux/module.h>
#include <linux/version.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/device.h>
#include <linux/bitops.h>
#include "pd10-i2c-read-policy.h"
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
static ssize_t status_show(struct device *d,struct device_attribute *a,char *buf)
{
 struct i2c_client *c=to_i2c_client(d); int rc;u8 v[8];
 if(c->addr==0x36){
  static const u8 regs[]={0,1,2,0x0f,0x10,7,8,9};unsigned int i;
  for(i=0;i<ARRAY_SIZE(regs);i++){rc=rd(c,regs[i],v+i,1);if(rc)return sysfs_emit(buf,"NCP1851 register %02x read error=%d (no writes)\n",regs[i],rc);}
  return sysfs_emit(buf,"NCP1851 STATUS=%02x STATE=%u CTRL1=%02x CTRL2=%02x IBAT_SET=%02x MISC_SET=%02x CHG_EN=%u OTG=%u NTC_PRESENT=%u NTC_ENABLE=%u WDT_DISABLED=%u VIN_SNS=%02x VBAT_SNS=%02x TEMP_SNS=%02x (configuration/sense, not measured current)\n",v[0],v[0]>>4,v[1],v[2],v[3],v[4],!!(v[1]&BIT(6)),!!(v[1]&BIT(5)),!!(v[0]&BIT(2)),!!(v[1]&BIT(4)),!!(v[2]&BIT(7)),v[5],v[6],v[7]);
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
