// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 KPD controller, vendor register layout from kpd.c. Polled input
 * deliberately avoids guessing the board's EINT polarity or PMIC power key.
 * No register writes; no guessed key assignments. */
#include <linux/module.h>
#include <linux/input.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include "pd10-keypad-policy.h"
struct pd10_kpd {
 void __iomem *base;
 u16 last[PD10_KPD_BANKS], candidate[PD10_KPD_BANKS];
 unsigned short keycodes[PD10_KPD_KEYS];
};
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
 input->name="PD10 MT6575 matrix keypad";input->id.bustype=BUS_HOST;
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
