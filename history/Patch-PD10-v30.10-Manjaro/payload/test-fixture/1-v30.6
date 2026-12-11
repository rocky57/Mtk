// SPDX-License-Identifier: GPL-2.0-only
/* PD10 MT6329 bank0: only the four verified board rails. Never turn off
 * a shared rail. Permit only the documented board VGP2 and SD VGP
 * live transitions when software-owned. Never override HW ownership. */
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/regulator/of_regulator.h>
#include <linux/version.h>
#define VMCH (0xaa + 1)
#define VGP (0xae + 1)
#define VGP2 0xb2
#define VUSB 0x9b
#define QI_EN BIT(7)
#define ON_CTRL BIT(1)
#define SW_EN BIT(0)
#define VSEL GENMASK(6,4)
static const unsigned int volts[]={1300000,1500000,1800000,2500000,2800000,3000000,3300000,3300000};
/* Stock upmu_status_* functions read the following bank0 status bits. */
static int pd10_rail_is_enabled(struct regulator_dev *r)
{
 struct regmap *m=rdev_get_regmap(r);unsigned int v,reg=4,mask,con;int rc;
 switch(r->desc->enable_reg){
 case VMCH: mask=BIT(4);break;
 case VGP: mask=BIT(3);break;
 case VGP2: mask=BIT(2);break;
 case VUSB: reg=3;mask=BIT(1);break;
 default: return -EINVAL;
 }
 rc=regmap_read(m,reg,&v);if(rc)return rc;
 rc=regmap_read(m,r->desc->enable_reg,&con);if(rc)return rc;
 /* Both hardware indicators must be off before changing voltage. Treat
  * disagreement conservatively as a live rail. */
 return !!((v&mask)||(con&QI_EN));
}
/* PD10 stock msdc_sd1_power (c0333564), called with 3300 mV at
 * c0333710 and c03352b8, requests VGP and VMCH. hwPowerOn on its first
 * request selects voltage before enabling. VGP2 touch is 3000 mV.
 * These are the only live selector transitions we permit. */
static bool pd10_live_transition_allowed(unsigned int reg,unsigned int v,unsigned int sel)
{
 unsigned int old=(v&VSEL)>>4;
 if(!(v&SW_EN)||(v&ON_CTRL))return false;
 return (reg==VGP2 && old==4 && sel==5) ||
        (reg==VGP && old==2 && (sel==6 || sel==7));
}
static int pd10_rail_set_voltage_sel(struct regulator_dev *r,unsigned int sel)
{
 struct regmap *m=rdev_get_regmap(r);unsigned int v,reg=r->desc->enable_reg;int rc,on;
 if(sel>=ARRAY_SIZE(volts)||reg==VUSB)return -EINVAL;
 if((reg==VGP2 && sel!=5)||((reg==VMCH||reg==VGP)&&sel<6))return -EINVAL;
 rc=regmap_read(m,reg,&v);if(rc)return rc;
 if(volts[(v&VSEL)>>4]==volts[sel])return 0;
 on=pd10_rail_is_enabled(r);if(on<0)return on;
 /* Only the two stock first-request voltages on software-owned rails.
  * Do not change ON_CTRL, SW_EN or unrelated PMIC fields. */
 if((on||(v&(SW_EN|ON_CTRL))) && !pd10_live_transition_allowed(reg,v,sel)){
  dev_err(&r->dev,"PD10 PMIC %s: refuse live/HW reg=%02x sw=%u hw=%u on=%d\n",r->desc->name,v,!!(v&SW_EN),!!(v&ON_CTRL),on);
  dev_err(&r->dev,"PD10 PMIC %s: selector %u -> %u uV blocked\n",r->desc->name,volts[(v&VSEL)>>4],volts[sel]);
  return -EPERM;
 }
 if(on||(v&SW_EN))dev_info(&r->dev,"PD10 PMIC %s: stock live %u -> %u uV reg=%02x\n",r->desc->name,volts[(v&VSEL)>>4],volts[sel],v);
 rc=regmap_update_bits(m,reg,VSEL,sel<<4);if(rc)return rc;
 usleep_range(2000,3000);
 rc=regmap_read(m,reg,&v);if(rc)return rc;
 if(((v&VSEL)>>4)!=sel)return -EIO;
 dev_info(&r->dev,"PD10 PMIC %s: selector verified %u uV reg=%02x\n",r->desc->name,volts[sel],v);
 return 0;
}
static int pd10_rail_enable(struct regulator_dev *r)
{
 struct regmap *m=rdev_get_regmap(r);unsigned int v,reg=r->desc->enable_reg;int rc,on,i;
 rc=regmap_read(m,reg,&v);if(rc)return rc;
 if(reg!=VUSB){
  rc=pd10_rail_set_voltage_sel(r,reg==VGP2?5:6);if(rc)return rc;
  rc=regmap_read(m,reg,&v);if(rc)return rc;
 }
 on=pd10_rail_is_enabled(r);if(on<0)return on;
 if(on)return 0;
 if(v&ON_CTRL)return -EPERM;
 /* Stock enable writes SW_EN even when it is already set. In the
  * observed VGP2 reg=0x41, QI is zero although SW_EN is one. Reassert
  * that bit once (without toggling the rail off); still require status. */
 rc=regmap_write_bits(m,reg,SW_EN,SW_EN);if(rc)return rc;
 for(i=0;i<20;i++){
  on=pd10_rail_is_enabled(r);if(on<0)return on;
  if(on){dev_info(&r->dev,"PD10 PMIC %s: enabled\n",r->desc->name);return 0;}
  usleep_range(1000,1500);
 }
 dev_err(&r->dev,"PD10 PMIC %s: enable timed out\n",r->desc->name);
 return -ETIMEDOUT;
}
/* Only the card rail VMCH may be switched off by the regulator core.
 * Stock msdc_sd1_power uses VMCH. No forced disable, no VGP power-off. */
static int pd10_vmch_disable(struct regulator_dev *r)
{
 struct regmap *m=rdev_get_regmap(r);unsigned int v;int rc,i,on;
 if(r->desc->enable_reg!=VMCH)return -EPERM;
 rc=regmap_read(m,VMCH,&v);if(rc)return rc;
 if(v&ON_CTRL)return -EPERM;
 rc=regmap_write_bits(m,VMCH,SW_EN,0);if(rc)return rc;
 for(i=0;i<30;i++){
  on=pd10_rail_is_enabled(r);if(on<0){rc=on;break;}
  if(!on){dev_info(&r->dev,"PD10 PMIC VMCH off verified\n");return 0;}
  usleep_range(1000,1500);
 }
 /* Roll back on failed status read or timeout. */
 if(regmap_write_bits(m,VMCH,SW_EN,SW_EN))dev_err(&r->dev,"PD10 PMIC VMCH rollback write failed\n");
 return rc<0?rc:-ETIMEDOUT;
}
static const struct regulator_ops vmchops={.enable=pd10_rail_enable,.disable=pd10_vmch_disable,.is_enabled=pd10_rail_is_enabled,
 .get_voltage_sel=regulator_get_voltage_sel_regmap,.set_voltage_sel=pd10_rail_set_voltage_sel,
 .list_voltage=regulator_list_voltage_table};
static const struct regulator_ops ops={.enable=pd10_rail_enable,.is_enabled=pd10_rail_is_enabled,
 .get_voltage_sel=regulator_get_voltage_sel_regmap,.set_voltage_sel=pd10_rail_set_voltage_sel,
 .list_voltage=regulator_list_voltage_table};
static const struct regulator_ops fixedops={.enable=pd10_rail_enable,.is_enabled=pd10_rail_is_enabled};
/* Deliberately omit .of_match: parse the nodes explicitly, preserving the
 * exact constraints but not applying them during provider registration.
 * Consumers request their voltage separately, so a failed SD rail cannot
 * prevent registering the USB/touch rails. */
#define RAIL(n,r,i) { .name=n,.id=i,.type=REGULATOR_VOLTAGE, \
 .owner=THIS_MODULE,.ops=(r)==VMCH?&vmchops:&ops,.n_voltages=ARRAY_SIZE(volts),.volt_table=volts, \
 .vsel_reg=r,.vsel_mask=VSEL,.enable_reg=r,.enable_mask=SW_EN,.enable_time=1000 }
static const struct regulator_desc rails[]={RAIL("vmch",VMCH,0),RAIL("vgp",VGP,1),RAIL("vgp2",VGP2,2),
 {.name="vusb",.id=3,.type=REGULATOR_VOLTAGE,.owner=THIS_MODULE,.ops=&fixedops,.n_voltages=1,.fixed_uV=3300000,.enable_reg=VUSB,.enable_mask=SW_EN,.enable_time=1000}};
static const struct regmap_config map_config={.reg_bits=8,.val_bits=8,.max_register=0xff,.cache_type=REGCACHE_NONE,.use_single_read=true,.use_single_write=true};
static int pd10_pmic_probe(struct i2c_client *client)
{
 struct device *d=&client->dev;struct device_node *np,*child;struct regmap *m;unsigned int lo,hi,v,st3,st4;int i,rc;
 struct regulator_config config={.dev=d};
 dev_info(d,"PD10 PMIC: begin I2C bus=%d addr=%02x\n",client->adapter->nr,client->addr);
 if(!of_machine_is_compatible("yecon,pd10")||client->addr!=0x60)return -ENODEV;
 m=devm_regmap_init_i2c(client,&map_config);if(IS_ERR(m))return dev_err_probe(d,PTR_ERR(m),"PD10 PMIC regmap init\n");
 rc=regmap_read(m,0,&lo);if(rc)return dev_err_probe(d,rc,"PD10 PMIC ID low read\n");
 rc=regmap_read(m,1,&hi);if(rc)return dev_err_probe(d,rc,"PD10 PMIC ID high read\n");
 dev_info(d,"PD10 PMIC ID %02x%02x\n",hi,lo);
 if(lo!=0x29||(hi!=0&&hi!=0x10))return dev_err_probe(d,-ENODEV,"PD10 PMIC unexpected ID\n");
 rc=regmap_read(m,3,&st3);if(rc)return dev_err_probe(d,rc,"PD10 PMIC status 03 read\n");
 rc=regmap_read(m,4,&st4);if(rc)return dev_err_probe(d,rc,"PD10 PMIC status 04 read\n");
 dev_info(d,"PD10 PMIC status 03=%02x 04=%02x\n",st3,st4);
 config.regmap=m;
 np=of_get_child_by_name(d->of_node,"regulators");if(!np)return dev_err_probe(d,-EINVAL,"PD10 PMIC missing regulators node\n");
 for(i=0;i<ARRAY_SIZE(rails);i++){
  struct regulator_dev *r;struct regulator_init_data *data;int target=i==2?3000000:3300000;
  rc=regmap_read(m,rails[i].enable_reg,&v);if(rc){dev_err(d,"PD10 PMIC %s register read error %d\n",rails[i].name,rc);goto out;}
  dev_info(d,"PD10 PMIC %s reg=%02x sw=%u qi=%u hw=%u uV=%u\n",rails[i].name,v,!!(v&SW_EN),!!(v&QI_EN),!!(v&ON_CTRL),i==3?3300000:volts[(v&VSEL)>>4]);
  child=of_get_child_by_name(np,rails[i].name);
  if(!child){rc=-EINVAL;dev_err(d,"PD10 PMIC missing %s DT node\n",rails[i].name);goto out;}
  data=of_get_regulator_init_data(d,child,&rails[i]);
  if(!data||data->constraints.min_uV!=target||data->constraints.max_uV!=target){rc=-EINVAL;of_node_put(child);dev_err(d,"PD10 PMIC %s invalid DT constraints\n",rails[i].name);goto out;}
  data->constraints.apply_uV=false;
  if(i!=3)data->constraints.valid_ops_mask|=REGULATOR_CHANGE_VOLTAGE;
  config.of_node=child;config.init_data=data;
  r=devm_regulator_register(d,&rails[i],&config);
  of_node_put(child);
  if(IS_ERR(r)){rc=PTR_ERR(r);dev_err(d,"PD10 PMIC %s registration failed %d\n",rails[i].name,rc);goto out;}
  dev_info(d,"PD10 PMIC %s registered\n",rails[i].name);
 }
 rc=0;dev_info(d,"PD10 PMIC READY: 4 rails registered\n");
out:of_node_put(np);return rc;
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6329-sd"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct i2c_driver drv={.driver={.name="pd10-mt6329",.of_match_table=ids},
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,3,0)
 .probe=pd10_pmic_probe,
#else
 .probe_new=pd10_pmic_probe,
#endif
};
module_i2c_driver(drv);
MODULE_LICENSE("GPL");
