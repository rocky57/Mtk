/*
 * MT6575 SYSIRQ polarity subset used by Linux irq-mtk-sysirq.
 * Four words cover 128 SPI inputs. Inputs are physical pin levels;
 * outputs are pin_level XOR polarity_bit, as seen by the GIC.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/irq.h"
#include "hw/sysbus.h"
#include "migration/vmstate.h"

#define TYPE_PD10_SYSIRQ "pd10-sysirq"
OBJECT_DECLARE_SIMPLE_TYPE(PD10SysirqState, PD10_SYSIRQ)

struct PD10SysirqState {
    SysBusDevice parent_obj;
    MemoryRegion mmio;
    qemu_irq out[128];
    uint32_t polarity[4];
    uint32_t pin_level[4];
};

static void pd10_sysirq_update_word(PD10SysirqState *s, unsigned int word)
{
    uint32_t levels = s->pin_level[word] ^ s->polarity[word];
    unsigned int bit;

    for (bit = 0; bit < 32; bit++) {
        qemu_set_irq(s->out[word * 32 + bit], (levels >> bit) & 1);
    }
}

static void pd10_sysirq_set_pin(void *opaque, int irq, int level)
{
    PD10SysirqState *s = opaque;
    uint32_t mask = 1U << (irq & 31);
    unsigned int word = irq / 32;

    if (level) {
        s->pin_level[word] |= mask;
    } else {
        s->pin_level[word] &= ~mask;
    }
    qemu_set_irq(s->out[irq],
                 !!((s->pin_level[word] ^ s->polarity[word]) & mask));
}

static uint64_t pd10_sysirq_read(void *opaque, hwaddr offset, unsigned size)
{
    PD10SysirqState *s = opaque;

    return s->polarity[offset / 4];
}

static void pd10_sysirq_write(void *opaque, hwaddr offset, uint64_t value,
                              unsigned size)
{
    PD10SysirqState *s = opaque;
    unsigned int word = offset / 4;

    s->polarity[word] = value;
    pd10_sysirq_update_word(s, word);
}

static const MemoryRegionOps pd10_sysirq_ops = {
    .read = pd10_sysirq_read,
    .write = pd10_sysirq_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
    .impl = { .min_access_size = 4, .max_access_size = 4 },
};

static void pd10_sysirq_reset(DeviceState *dev)
{
    PD10SysirqState *s = PD10_SYSIRQ(dev);
    unsigned int i;

    memset(s->polarity, 0, sizeof(s->polarity));
    /*
     * Do not erase external pin levels on controller reset. Peripheral
     * devices drive their reset level independently; recompute either way.
     */
    for (i = 0; i < 4; i++) {
        pd10_sysirq_update_word(s, i);
    }
}

static void pd10_sysirq_init(Object *obj)
{
    PD10SysirqState *s = PD10_SYSIRQ(obj);

    memory_region_init_io(&s->mmio, obj, &pd10_sysirq_ops, s,
                          TYPE_PD10_SYSIRQ, 0x10);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    qdev_init_gpio_in(DEVICE(obj), pd10_sysirq_set_pin, 128);
    qdev_init_gpio_out(DEVICE(obj), s->out, 128);
}

/* No migration contract is claimed for this initial hardware laboratory. */
static const VMStateDescription pd10_sysirq_vmstate = {
    .name = TYPE_PD10_SYSIRQ,
    .unmigratable = true,
};

static void pd10_sysirq_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);

    dc->user_creatable = false;
    dc->vmsd = &pd10_sysirq_vmstate;
    device_class_set_legacy_reset(dc, pd10_sysirq_reset);
}

static const TypeInfo pd10_sysirq_type = {
    .name = TYPE_PD10_SYSIRQ,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(PD10SysirqState),
    .instance_init = pd10_sysirq_init,
    .class_init = pd10_sysirq_class_init,
};

static void pd10_sysirq_register(void)
{
    type_register_static(&pd10_sysirq_type);
}
type_init(pd10_sysirq_register)
