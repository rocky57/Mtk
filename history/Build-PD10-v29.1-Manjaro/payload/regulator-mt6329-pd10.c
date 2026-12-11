// SPDX-License-Identifier: GPL-2.0-only
/* MT6329 bank0 SD rail subset. Read chip ID and both rails first. Do not
 * change voltage selectors, disable shared supplies or touch other rails. */
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/version.h>
/* Vendor LDO base addresses point to CON0 (calibration). The actual
 * voltage / enable register is CON1 = base + 1, not CON0. */
#define VMCH (0xaa + 1)
#define VGP (0xae + 1)
#define VGP2 0xb2
#define VUSB 0x9b
#define QI_EN BIT(7)
#define ON_CTRL BIT(1)
#define VSEL GENMASK(6,4)
static const unsigned int volts[]={1300000,1500000,1800000,2500000,2800000,3000000,3300000,3300000};
static int pd10_rail_is_enabled(struct regulator_dev *r)
{
 unsigned int v,reg=r->desc->enable_reg,mask=QI_EN;int rc;
 /* Vendor upmu_status_vgp2/upmu_status_vusb read separate status bytes. */
 if(reg==VGP2){reg=4;mask=BIT(2);}else if(reg==VUSB){reg=3;mask=BIT(1);}
 rc=regmap_read(rdev_get_regmap(r),reg,&v);return rc?rc:!!(v&mask);
}
static int pd10_rail_enable(struct regulator_dev *r)
{
 struct regmap *m=rdev_get_regmap(r);unsigned int v,reg=r->desc->enable_reg;int rc,on;
 rc=regmap_read(m,reg,&v);if(rc)return rc;
 on=pd10_rail_is_enabled(r);if(on<0)return on;
 if(reg==VGP2){
  if(((v&VSEL)>>4)!=5){if(on||(v&BIT(0)))return -EPERM;rc=regmap_update_bits(m,reg,VSEL,5<<4);if(rc)return rc;}
 }else if(reg!=VUSB&&((v&VSEL)>>4)<6){dev_err(&r->dev,"SD rail not 3.3V; refusing change\n");return -EPERM;}
 if(on)return 0;
 if(reg!=VGP2&&reg!=VUSB&&(v&ON_CTRL))return -EPERM;
 rc=regulator_enable_regmap(r);if(rc)return rc;
 for(rc=0;rc<10;rc++){int x=pd10_rail_is_enabled(r);if(x<0)return x;if(x)return 0;udelay(1000);}
 return -ETIMEDOUT;
}
static const struct regulator_ops ops={.enable=pd10_rail_enable,.is_enabled=pd10_rail_is_enabled,
 .get_voltage_sel=regulator_get_voltage_sel_regmap,.list_voltage=regulator_list_voltage_table};
static const struct regulator_ops fixedops={.enable=pd10_rail_enable,.is_enabled=pd10_rail_is_enabled};
#define RAIL(n,r,i) { .name=n,.of_match=n,.regulators_node="regulators",.id=i,.type=REGULATOR_VOLTAGE, \
 .owner=THIS_MODULE,.ops=&ops,.n_voltages=ARRAY_SIZE(volts),.volt_table=volts, \
 .vsel_reg=r,.vsel_mask=VSEL,.enable_reg=r,.enable_mask=BIT(0),.enable_time=1000 }
static const struct regulator_desc rails[]={RAIL("vmch",VMCH,0),RAIL("vgp",VGP,1),{.name="vgp2",.of_match="vgp2",.regulators_node="regulators",.id=2,.type=REGULATOR_VOLTAGE,.owner=THIS_MODULE,.ops=&fixedops,.n_voltages=1,.fixed_uV=3000000,.enable_reg=VGP2,.enable_mask=BIT(0),.enable_time=1000},
 {.name="vusb",.of_match="vusb",.regulators_node="regulators",.id=3,.type=REGULATOR_VOLTAGE,.owner=THIS_MODULE,.ops=&fixedops,.n_voltages=1,.fixed_uV=3300000,.enable_reg=VUSB,.enable_mask=BIT(0),.enable_time=1000}};
static const struct regmap_config map_config={.reg_bits=8,.val_bits=8,.max_register=0xff,.cache_type=REGCACHE_NONE,.use_single_read=true,.use_single_write=true};
static int pd10_pmic_probe(struct i2c_client *client)
{
 struct device *d=&client->dev; struct regmap *m; unsigned int lo,hi,v; int i,rc;
 struct regulator_config config={.dev=d};
 if(!of_machine_is_compatible("yecon,pd10")||client->addr!=0x60) return -ENODEV;
 m=devm_regmap_init_i2c(client,&map_config); if(IS_ERR(m)) return PTR_ERR(m);
 rc=regmap_read(m,0,&lo); if(rc) return rc;
 rc=regmap_read(m,1,&hi); if(rc) return rc;
 if(lo!=0x29||(hi!=0&&hi!=0x10)) { dev_err(d,"unexpected MT6329 ID %02x%02x\n",hi,lo); return -ENODEV; }
 dev_info(d,"MT6329 ID %02x%02x\n",hi,lo); config.regmap=m;
 for(i=0;i<ARRAY_SIZE(rails);i++) {
  struct regulator_dev *r;
  rc=regmap_read(m,rails[i].enable_reg,&v); if(rc) return rc;
  dev_info(d,"%s initial=%02x requested=%u actual=%u uV=%u\n",rails[i].name,v,v&1,!!(v&QI_EN),volts[(v&VSEL)>>4]);
  r=devm_regulator_register(d,&rails[i],&config); if(IS_ERR(r)) return PTR_ERR(r);
 }
 return 0;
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
