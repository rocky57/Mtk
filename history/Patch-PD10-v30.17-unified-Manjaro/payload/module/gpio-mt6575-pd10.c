// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 basic GPIO provider. Explicit pinmux requests only; no automatic board pin changes. */
#include <linux/gpio/driver.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/pinconf-generic.h>
#include <linux/pinctrl/pinctrl.h>
#include <linux/pinctrl/pinmux.h>
#include <linux/pinctrl/pinconf.h>
#include <linux/pinctrl/machine.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>

#define NGPIO 232
#define DIR 0x000
#define PULLEN 0x200
#define PULLSEL 0x400
#define DOUT 0x800
#define DIN 0xa00
#define MODE 0xc00
#define GROUP_STRIDE 0x10
#define SET 0x4
#define CLR 0x8

struct pd10_gpio { struct gpio_chip gc; void __iomem *base; spinlock_t lock;
 struct pinctrl_desc desc; struct pinctrl_dev *pct;
 struct pinctrl_pin_desc pins[NGPIO]; const char *names[NGPIO]; unsigned int numbers[NGPIO];
};
static void __iomem *reg(struct pd10_gpio *g, unsigned int bank, unsigned int pin)
{ return g->base + bank + (pin / 16) * GROUP_STRIDE; }
static bool get_bit(struct pd10_gpio *g, unsigned int bank, unsigned int pin)
{ return !!(readw(reg(g, bank, pin)) & BIT(pin % 16)); }
static void put_bit(struct pd10_gpio *g, unsigned int bank, unsigned int pin, bool value)
{ writew(BIT(pin % 16), reg(g, bank, pin) + (value ? SET : CLR)); }
static unsigned int get_mode(struct pd10_gpio *g, unsigned int pin)
{ return (readl(g->base + MODE + (pin / 5) * GROUP_STRIDE) >> (3 * (pin % 5))) & 7; }
static int pd10_gpio_get_dir(struct gpio_chip *gc, unsigned int pin)
{ return get_bit(gpiochip_get_data(gc), DIR, pin) ? GPIO_LINE_DIRECTION_OUT : GPIO_LINE_DIRECTION_IN; }
static int pd10_gpio_input(struct gpio_chip *gc, unsigned int pin)
{
 struct pd10_gpio *g = gpiochip_get_data(gc);
 if (get_mode(g, pin)) return -EBUSY;
 put_bit(g, DIR, pin, false);
 return 0;
}
static int pd10_gpio_output(struct gpio_chip *gc, unsigned int pin, int value)
{
 struct pd10_gpio *g = gpiochip_get_data(gc);
 unsigned long flags;
 if (get_mode(g, pin)) return -EBUSY;
 spin_lock_irqsave(&g->lock, flags);
 put_bit(g, DOUT, pin, value);
 put_bit(g, DIR, pin, true);
 spin_unlock_irqrestore(&g->lock, flags);
 return 0;
}
static int pd10_gpio_get(struct gpio_chip *gc, unsigned int pin)
{
 struct pd10_gpio *g = gpiochip_get_data(gc);
 return get_mode(g, pin) ? -EBUSY : get_bit(g, DIN, pin);
}
static void pd10_gpio_set(struct gpio_chip *gc, unsigned int pin, int value)
{
 struct pd10_gpio *g = gpiochip_get_data(gc);
 if (!get_mode(g, pin)) put_bit(g, DOUT, pin, value);
}
static int pd10_gpio_config(struct gpio_chip *gc, unsigned int pin, unsigned long config)
{
 struct pd10_gpio *g = gpiochip_get_data(gc);
 unsigned long flags;
 enum pin_config_param p = pinconf_to_config_param(config);
 if (p == PIN_CONFIG_INPUT_ENABLE) { if (!pinconf_to_config_argument(config)) return -EINVAL; put_bit(g, DIR, pin, false); return 0; }
 if (p != PIN_CONFIG_BIAS_DISABLE && p != PIN_CONFIG_BIAS_PULL_UP && p != PIN_CONFIG_BIAS_PULL_DOWN)
  return -ENOTSUPP;
 if (p != PIN_CONFIG_BIAS_DISABLE && !pinconf_to_config_argument(config)) return -EINVAL;
 spin_lock_irqsave(&g->lock, flags);
 put_bit(g, PULLEN, pin, false);
 if (p != PIN_CONFIG_BIAS_DISABLE) {
  put_bit(g, PULLSEL, pin, p == PIN_CONFIG_BIAS_PULL_UP);
  put_bit(g, PULLEN, pin, true);
 }
 spin_unlock_irqrestore(&g->lock, flags);
 return 0;
}
/* One group per GPIO pin. Modes 1..7 are numeric hardware mux values,
 * not claims about specific peripheral routing. DT consumers must provide
 * verified board mapping before requesting them. */
static const char * const functions[]={"gpio","mode1","mode2","mode3","mode4","mode5","mode6","mode7"};
static int groups(struct pinctrl_dev *p) { return NGPIO; }
static const char *group_name(struct pinctrl_dev *p,unsigned int g)
{ struct pd10_gpio *d=pinctrl_dev_get_drvdata(p); return d->names[g]; }
static int group_pins(struct pinctrl_dev *p,unsigned int g,const unsigned int **pins,unsigned int *n)
{ struct pd10_gpio *d=pinctrl_dev_get_drvdata(p); *pins=&d->numbers[g]; *n=1; return 0; }
static int funcs(struct pinctrl_dev *p) { return ARRAY_SIZE(functions); }
static const char *func_name(struct pinctrl_dev *p,unsigned int f) { return functions[f]; }
static int func_groups(struct pinctrl_dev *p,unsigned int f,const char * const **groups,unsigned int *n)
{ struct pd10_gpio *d=pinctrl_dev_get_drvdata(p); *groups=d->names; *n=NGPIO; return 0; }
static int set_mux(struct pinctrl_dev *p,unsigned int f,unsigned int g)
{
 struct pd10_gpio *d=pinctrl_dev_get_drvdata(p); unsigned long flags;
 void __iomem *r; unsigned int shift; u32 v,old;
 if(g>=NGPIO||f>=ARRAY_SIZE(functions)) return -EINVAL;
 r=d->base+MODE+(g/5)*GROUP_STRIDE; shift=3*(g%5);
 spin_lock_irqsave(&d->lock,flags);
 v=readl(r); old=v; writel((v&~(7U<<shift))|(f<<shift),r);
 v=readl(r); spin_unlock_irqrestore(&d->lock,flags);
 if(((v>>shift)&7)!=f) return -EIO;
 if((g==163||(g>=176 && g<=181)) && f==1) dev_info(d->gc.parent,"MSDC1 pinmux GPIO%u %u->%u verified dir=%u pullen=%u pullup=%u din=%u\n",g,(old>>shift)&7,f,get_bit(d,DIR,g),get_bit(d,PULLEN,g),get_bit(d,PULLSEL,g),get_bit(d,DIN,g));
 return 0;
}
static int gpio_mux_request(struct pinctrl_dev *p, struct pinctrl_gpio_range *range, unsigned int pin)
{
 /* A named DT consumer explicitly requests this line as GPIO. */
 return set_mux(p,0,pin);
}
static int pin_get(struct pinctrl_dev *p,unsigned int pin,unsigned long *cfg)
{
 struct pd10_gpio *d=pinctrl_dev_get_drvdata(p); bool en=get_bit(d,PULLEN,pin),up=get_bit(d,PULLSEL,pin);
 switch(pinconf_to_config_param(*cfg)) {
 case PIN_CONFIG_BIAS_DISABLE: if(en) return -EINVAL; break;
 case PIN_CONFIG_BIAS_PULL_UP: if(!en||!up) return -EINVAL; break;
 case PIN_CONFIG_BIAS_PULL_DOWN: if(!en||up) return -EINVAL; break;
 default: return -ENOTSUPP;
 }
 *cfg=pinconf_to_config_packed(pinconf_to_config_param(*cfg),1); return 0;
}
static int pin_set(struct pinctrl_dev *p,unsigned int pin,unsigned long *cfg,unsigned int n)
{
 struct pd10_gpio *d=pinctrl_dev_get_drvdata(p); unsigned int i; int rc;
 for(i=0;i<n;i++){rc=pd10_gpio_config(&d->gc,pin,cfg[i]);if(rc)return rc;} return 0;
}
static const struct pinctrl_ops pc_ops={.get_groups_count=groups,.get_group_name=group_name,.get_group_pins=group_pins,
 .dt_node_to_map=pinconf_generic_dt_node_to_map_pin,.dt_free_map=pinconf_generic_dt_free_map};
static const struct pinmux_ops pm_ops={.get_functions_count=funcs,.get_function_name=func_name,.get_function_groups=func_groups,.set_mux=set_mux,.gpio_request_enable=gpio_mux_request,.strict=true};
static const struct pinconf_ops conf_ops={.is_generic=true,.pin_config_get=pin_get,.pin_config_set=pin_set};
/* Inspect current CD pin and the six SD muxes, without changing any pin. */
static ssize_t sd_pins_show(struct device *dev,struct device_attribute *attr,char *buf)
{
 struct pd10_gpio *g=dev_get_drvdata(dev);
 return sysfs_emit(buf,"GPIO163 DIN=%u MODE=%u PULLEN=%u PULLUP=%u; GPIO176-181 MUX=%u%u%u%u%u%u\n",
  get_bit(g,DIN,163),get_mode(g,163),get_bit(g,PULLEN,163),get_bit(g,PULLSEL,163),
  get_mode(g,176),get_mode(g,177),get_mode(g,178),get_mode(g,179),get_mode(g,180),get_mode(g,181));
}
static DEVICE_ATTR_RO(sd_pins);
static ssize_t charger_pin_show(struct device *dev,struct device_attribute *attr,char *buf)
{
 struct pd10_gpio *g=dev_get_drvdata(dev);
 return sysfs_emit(buf,"GPIO83 MODE=%u DIR=%u DIN=%u DOUT=%u PULLEN=%u PULLUP=%u (read-only; electrical role not confirmed)\n",get_mode(g,83),get_bit(g,DIR,83),get_bit(g,DIN,83),get_bit(g,DOUT,83),get_bit(g,PULLEN,83),get_bit(g,PULLSEL,83));
}
static DEVICE_ATTR_RO(charger_pin);
static struct attribute *sd_attrs[]={&dev_attr_sd_pins.attr,&dev_attr_charger_pin.attr,NULL};
static const struct attribute_group sd_group={.attrs=sd_attrs};
static int pd10_gpio_probe(struct platform_device *pdev)
{
 struct device *dev = &pdev->dev;
 struct pd10_gpio *g;
 int ret,i;
 if (!of_machine_is_compatible("yecon,pd10")) return -ENODEV;
 g = devm_kzalloc(dev, sizeof(*g), GFP_KERNEL);
 if (!g) return -ENOMEM;
 g->base = devm_platform_ioremap_resource(pdev, 0);
 if (IS_ERR(g->base)) return PTR_ERR(g->base);
 spin_lock_init(&g->lock);
 g->gc.label = "mt6575-pd10-gpio"; g->gc.parent = dev;
 g->gc.owner = THIS_MODULE; g->gc.base = -1; g->gc.ngpio = NGPIO;
 g->gc.request = gpiochip_generic_request; g->gc.free = gpiochip_generic_free; g->gc.get_direction = pd10_gpio_get_dir;
 g->gc.direction_input = pd10_gpio_input; g->gc.direction_output = pd10_gpio_output;
 g->gc.get = pd10_gpio_get; g->gc.set = pd10_gpio_set; g->gc.set_config = pd10_gpio_config;
 for(i=0;i<NGPIO;i++) {
  g->names[i]=devm_kasprintf(dev,GFP_KERNEL,"gpio%d",i); if(!g->names[i]) return -ENOMEM;
  g->numbers[i]=i; g->pins[i].number=i; g->pins[i].name=g->names[i];
 }
 g->desc.name="mt6575-pd10-pinctrl"; g->desc.owner=THIS_MODULE; g->desc.pins=g->pins; g->desc.npins=NGPIO;
 g->desc.pctlops=&pc_ops; g->desc.pmxops=&pm_ops; g->desc.confops=&conf_ops;
 g->pct=devm_pinctrl_register(dev,&g->desc,g); if(IS_ERR(g->pct)) return PTR_ERR(g->pct);
 ret = devm_gpiochip_add_data(dev, &g->gc, g);
 if(ret)return ret;
 platform_set_drvdata(pdev,g);
 ret=devm_device_add_group(dev,&sd_group);
 if(ret)dev_warn(dev,"SD GPIO snapshot unavailable: %d\n",ret);
 dev_info(dev, "232 GPIO + numeric pinmux registered; no pins reconfigured at probe\n");
 return 0;
}
static const struct of_device_id pd10_gpio_ids[] = {
 { .compatible = "yecon,pd10-mt6575-gpio" }, { }
};
MODULE_DEVICE_TABLE(of, pd10_gpio_ids);
static struct platform_driver pd10_gpio_driver = {
 .probe = pd10_gpio_probe, .driver = { .name = "pd10-mt6575-gpio", .of_match_table = pd10_gpio_ids },
};
module_platform_driver(pd10_gpio_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Experimental MT6575 GPIO provider");
