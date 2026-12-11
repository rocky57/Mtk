// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 AUXADC: single conversion via the vendor register layout.
 * No charger policy, battery divider or calibration assumptions. */
#include <linux/module.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/iio/iio.h>
#define ADC_CON1 0x04
#define ADC_CON3 0x14
#define ADC_DAT0 0x18
#define ADC_READY BIT(12)
struct pd10_adc { void __iomem *base; struct clk *clk; struct mutex lock; };
static int adc_read(struct iio_dev *indio,const struct iio_chan_spec *chan,int *val,int *val2,long mask)
{
 struct pd10_adc *adc=iio_priv(indio);void __iomem *data;u16 old,v;int rc;
 if(chan->channel<0||chan->channel>13)return -EINVAL;
 /* Stock AUXADC input full scale 2500 mV / 4096 codes. This is not
  * the PMIC battery ADC or calibrated battery terminal voltage. */
 if(mask==IIO_CHAN_INFO_SCALE){*val=2500;*val2=12;return IIO_VAL_FRACTIONAL_LOG2;}
 if(mask!=IIO_CHAN_INFO_RAW)return -EINVAL;
 data=adc->base+ADC_DAT0+4*chan->channel;
 mutex_lock(&adc->lock);
 rc=clk_prepare_enable(adc->clk);if(rc)goto out;
 rc=readw_poll_timeout(adc->base+ADC_CON3,v,!(v&1),100,100000);if(rc)goto disable;
 old=readw(adc->base+ADC_CON1);
 /* No concurrent conversions or external trigger owner. */
 if(old){rc=-EBUSY;goto disable;}
 rc=readw_poll_timeout(data,v,!(v&ADC_READY),100,100000);if(rc)goto disable;
 writew(BIT(chan->channel),adc->base+ADC_CON1);
 rc=readw_poll_timeout(data,v,(v&ADC_READY),100,100000);
 writew(old,adc->base+ADC_CON1);
 if(!rc){*val=v&0xfff;rc=IIO_VAL_INT;}
 disable:clk_disable_unprepare(adc->clk);
 out:mutex_unlock(&adc->lock);return rc;
}
#define CH(n) { .type=IIO_VOLTAGE,.indexed=1,.channel=n,.info_mask_separate=BIT(IIO_CHAN_INFO_RAW),.info_mask_shared_by_type=BIT(IIO_CHAN_INFO_SCALE) }
static const struct iio_chan_spec channels[]={CH(0),CH(1),CH(2),CH(3),CH(4),CH(5),CH(6),CH(7),CH(8),CH(9),CH(10),CH(11),CH(12),CH(13)};
static const struct iio_info info={.read_raw=adc_read};
static int probe(struct platform_device *pdev)
{
 struct iio_dev *i;struct pd10_adc *a;struct device *d=&pdev->dev;
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 i=devm_iio_device_alloc(d,sizeof(*a));if(!i)return -ENOMEM;
 a=iio_priv(i);mutex_init(&a->lock);
 a->base=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(a->base))return PTR_ERR(a->base);
 a->clk=devm_clk_get(d,NULL);if(IS_ERR(a->clk))return PTR_ERR(a->clk);
 i->name="pd10-mt6575-auxadc";i->modes=INDIO_DIRECT_MODE;i->info=&info;i->channels=channels;i->num_channels=ARRAY_SIZE(channels);
 return devm_iio_device_register(d,i);
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6575-auxadc"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.driver={.name="pd10-auxadc",.of_match_table=ids}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
