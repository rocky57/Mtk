// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 KPD controller, stock PD10 matrix mapping and MT6329 power key.
 * Read-only polling; no guessed interrupt polarity or PMIC configuration. */
#include <linux/module.h>
#include <linux/input.h>
#include <linux/i2c.h>
#include <linux/regmap.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/ktime.h>
#include <linux/reboot.h>
#include "pd10-keypad-policy.h"
struct pd10_kpd {
 void __iomem *base;
 u16 last[PD10_KPD_BANKS], candidate[PD10_KPD_BANKS];
 unsigned short keycodes[PD10_KPD_KEYS];
 struct device_node *pmic_node;
 unsigned int power_last, power_candidate, power_samples, power_tick;
 struct pd10_pwrkey_hold power_hold;
};
static void pd10_put_node(void *data){of_node_put(data);}
/* The bound MT6329 regulator driver has already checked the silicon ID.
 * Serialize against its removal, use the same regmap and never modify PMIC. */
static int pd10_power_read(struct pd10_kpd *k,unsigned int *value)
{
 struct i2c_client *client;struct regmap *map;int rc=-ENODEV;
 if(!k->pmic_node)return rc;
 client=of_find_i2c_device_by_node(k->pmic_node);if(!client)return rc;
 device_lock(&client->dev);
 if(client->addr==0x60&&client->dev.driver&&
    of_device_is_compatible(client->dev.of_node,"yecon,pd10-mt6329-sd")){
  map=dev_get_regmap(&client->dev,NULL);if(map)rc=regmap_read(map,0x09,value);
 }
 device_unlock(&client->dev);put_device(&client->dev);return rc;
}
static bool pd10_power_poll(struct pd10_kpd *k,struct input_dev *input)
{
 unsigned int value,pressed;
 enum pd10_pwrkey_hold_action hold_act;
 if(!k->pmic_node||++k->power_tick<2)return false;
 k->power_tick=0;
 if(pd10_power_read(k,&value)){k->power_samples=0;return false;}
 pressed=pd10_powerkey_pressed(value);
 if(!k->power_samples||pressed!=k->power_candidate){k->power_candidate=pressed;k->power_samples=1;return false;}
 if(k->power_samples<2)k->power_samples++;
 hold_act=pd10_pwrkey_hold_update(&k->power_hold,pressed,(unsigned long long)ktime_to_ms(ktime_get_boottime()));
 if(hold_act==PD10_PWRKEY_HOLD_ORDERLY_OFF){
  dev_emerg(&input->dev,"PD10 POWER held 5s: initiating orderly poweroff\n");
  orderly_poweroff(true);
 }else if(hold_act==PD10_PWRKEY_HOLD_FORCE_OFF){
  dev_emerg(&input->dev,"PD10 POWER held 8s: forcing kernel poweroff\n");
  kernel_power_off();
 }
 if(pressed==k->power_last)return false;
 k->power_last=pressed;input_report_key(input,KEY_POWER,pressed);return true;
}
static void pd10_kpd_poll(struct input_dev *input)
{
 struct pd10_kpd *k=input_get_drvdata(input);
 unsigned int bank,bit,changed,now,code,scan;
 bool report=false;
 for(bank=0;bank<PD10_KPD_BANKS;bank++){
  now=readw(k->base+4+4*bank)&pd10_kpd_mask(bank);
  /* Require two matching samples, including release. */
  if(now!=k->candidate[bank]){k->candidate[bank]=now;continue;}
  changed=k->last[bank]^now;
  for(bit=0;bit<16 && bank*16+bit<PD10_KPD_KEYS;bit++){
   if(!(changed&BIT(bit)))continue;
   scan=bank*16+bit;code=READ_ONCE(k->keycodes[scan]);
   input_event(input,EV_MSC,MSC_SCAN,scan);
   if(code!=KEY_RESERVED && code<=KEY_MAX)
    input_report_key(input,code,pd10_kpd_pressed(now,bit));
   report=true;
  }
  k->last[bank]=now;
 }
 if(pd10_power_poll(k,input))report=true;
 if(report)input_sync(input);
}
static int pd10_kpd_probe(struct platform_device *pdev)
{
 struct device *dev=&pdev->dev;struct pd10_kpd *k;struct input_dev *input;
 u32 map[PD10_KPD_KEYS];unsigned int i;int rc,n;
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 k=devm_kzalloc(dev,sizeof(*k),GFP_KERNEL);if(!k)return -ENOMEM;
 k->base=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(k->base))return PTR_ERR(k->base);
 input=devm_input_allocate_device(dev);if(!input)return -ENOMEM;
 input->name="PD10 MT6575 matrix keypad";input->id.bustype=BUS_HOST;input->dev.parent=dev;
 k->pmic_node=of_parse_phandle(dev->of_node,"yecon,power-key-pmic",0);
 if(k->pmic_node){rc=devm_add_action_or_reset(dev,pd10_put_node,k->pmic_node);if(rc)return rc;input_set_capability(input,EV_KEY,KEY_POWER);}
 __set_bit(EV_REP,input->evbit);
 input->keycode=k->keycodes;input->keycodesize=sizeof(k->keycodes[0]);input->keycodemax=PD10_KPD_KEYS;
 __set_bit(EV_KEY,input->evbit);input_set_capability(input,EV_MSC,MSC_SCAN);
 if(of_find_property(dev->of_node,"yecon,keycodes",NULL)){
  n=of_property_count_u32_elems(dev->of_node,"yecon,keycodes");
  if(n!=PD10_KPD_KEYS)return -EINVAL;
  rc=of_property_read_u32_array(dev->of_node,"yecon,keycodes",map,PD10_KPD_KEYS);if(rc)return rc;
  for(i=0;i<PD10_KPD_KEYS;i++){
   if(map[i]>KEY_MAX)return -EINVAL;
   k->keycodes[i]=map[i];if(map[i]!=KEY_RESERVED)input_set_capability(input,EV_KEY,map[i]);
  }
 }else dev_info(dev,"Board key map absent; MSC_SCAN and runtime EVIOCSKEYCODE only\n");
 for(i=0;i<PD10_KPD_BANKS;i++)k->last[i]=k->candidate[i]=pd10_kpd_mask(i);
 input_set_drvdata(input,k);
 rc=input_setup_polling(input,pd10_kpd_poll);if(rc)return rc;
 input_set_poll_interval(input,20);
 return input_register_device(input);
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6575-keypad"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver pd10_kpd_driver={.probe=pd10_kpd_probe,.driver={.name="pd10-mt6575-keypad",.of_match_table=ids}};
module_platform_driver(pd10_kpd_driver);
MODULE_LICENSE("GPL");
