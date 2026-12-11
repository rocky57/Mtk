/*
 * MT6575 console UART: QEMU's real 16550 data/FIFO/IRQ model plus the
 * MediaTek extension registers accessed by Linux 5.19 8250_mtk.c.
 *
 * UART DMA, XON/XOFF/RTS/CTS extensions and fractional timing are not modeled.
 * This is the diagnostic UART, not an emulated MT6620 Bluetooth device.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/char/serial.h"
#include "hw/irq.h"
#include "hw/qdev-properties.h"
#include "hw/sysbus.h"
#include "migration/vmstate.h"

#define TYPE_PD10_UART "pd10-uart"
OBJECT_DECLARE_SIMPLE_TYPE(PD10UartState, PD10_UART)

#define PD10_UART_CLOCK 41708250U
#define UART_LCR_DLAB   0x80
#define UART_LSR_TEMT   0x40
#define MTK_HIGHS       0x09
#define MTK_SAMPLE_COUNT 0x0a
#define MTK_SAMPLE_POINT 0x0b
#define MTK_DMA_EN      0x13
#define MTK_DEBUG0      0x18

struct PD10UartState {
    SysBusDevice parent_obj;
    MemoryRegion mmio;
    SerialState serial;
    qemu_irq irq;
    uint8_t extension[0x100];
    uint8_t ier_extension;
};

static void pd10_uart_irq(void *opaque, int n, int level)
{
    PD10UartState *s = opaque;

    qemu_set_irq(s->irq, level);
}

static void pd10_uart_reclock(PD10UartState *s)
{
    uint32_t divisor = 16;

    if (s->extension[MTK_HIGHS] == 3) {
        divisor = s->extension[MTK_SAMPLE_COUNT] + 1;
    }
    s->serial.baudbase = PD10_UART_CLOCK / divisor;
    /* Reapply LCR to ask the existing serial core to recompute its timing. */
    serial_io_ops.write(&s->serial, 3, s->serial.lcr, 1);
}

static uint64_t pd10_uart_read(void *opaque, hwaddr offset, unsigned size)
{
    PD10UartState *s = opaque;
    unsigned int reg = offset >> 2;
    uint64_t value;

    if (reg < 8) {
        value = serial_io_ops.read(&s->serial, reg, 1);
        if (reg == 1 && !(s->serial.lcr & UART_LCR_DLAB)) {
            value |= s->ier_extension;
        }
        return value;
    }
    if (reg == MTK_DEBUG0) {
        return (s->serial.lsr & UART_LSR_TEMT) ? 0 : 1;
    }
    return s->extension[reg];
}

static void pd10_uart_write(void *opaque, hwaddr offset, uint64_t value,
                            unsigned size)
{
    PD10UartState *s = opaque;
    unsigned int reg = offset >> 2;

    if (reg < 8) {
        if (reg == 1 && !(s->serial.lcr & UART_LCR_DLAB)) {
            s->ier_extension = value & 0xf0;
            if (s->ier_extension) {
                qemu_log_mask(LOG_UNIMP,
                              "pd10-uart: extended flow-control IRQs unmodeled\n");
            }
        }
        serial_io_ops.write(&s->serial, reg, value & 0xff, 1);
        return;
    }
    if (reg == MTK_DEBUG0) {
        return;
    }
    if (reg == MTK_DMA_EN && value) {
        qemu_log_mask(LOG_UNIMP, "pd10-uart: DMA is not implemented\n");
        return; /* Do not acknowledge successful enabling of an absent DMA. */
    }
    s->extension[reg] = value & 0xff;
    if (reg == MTK_HIGHS || reg == MTK_SAMPLE_COUNT) {
        if (s->extension[MTK_HIGHS] != 0 &&
            s->extension[MTK_HIGHS] != 3) {
            qemu_log_mask(LOG_UNIMP,
                          "pd10-uart: only highspeed modes 0 and 3 modeled\n");
        }
        pd10_uart_reclock(s);
    }
}

static const MemoryRegionOps pd10_uart_ops = {
    .read = pd10_uart_read,
    .write = pd10_uart_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
    .impl = { .min_access_size = 4, .max_access_size = 4 },
};

static void pd10_uart_reset(DeviceState *dev)
{
    PD10UartState *s = PD10_UART(dev);

    memset(s->extension, 0, sizeof(s->extension));
    s->extension[MTK_SAMPLE_POINT] = 0xff;
    s->ier_extension = 0;
    s->serial.baudbase = PD10_UART_CLOCK / 16;
}

static void pd10_uart_realize(DeviceState *dev, Error **errp)
{
    PD10UartState *s = PD10_UART(dev);

    qdev_realize(DEVICE(&s->serial), NULL, errp);
}

static void pd10_uart_unrealize(DeviceState *dev)
{
    PD10UartState *s = PD10_UART(dev);

    qdev_unrealize(DEVICE(&s->serial));
}

static void pd10_uart_init(Object *obj)
{
    PD10UartState *s = PD10_UART(obj);

    object_initialize_child(obj, "serial", &s->serial, TYPE_SERIAL);
    object_property_add_alias(obj, "chardev", OBJECT(&s->serial), "chardev");
    qdev_prop_set_uint32(DEVICE(&s->serial), "baudbase", PD10_UART_CLOCK / 16);
    s->serial.irq = qemu_allocate_irq(pd10_uart_irq, s, 0);
    memory_region_init_io(&s->mmio, obj, &pd10_uart_ops, s, TYPE_PD10_UART, 0x400);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
}

static void pd10_uart_finalize(Object *obj)
{
    PD10UartState *s = PD10_UART(obj);

    qemu_free_irq(s->serial.irq);
}

static const VMStateDescription pd10_uart_vmstate = {
    .name = TYPE_PD10_UART,
    .unmigratable = true,
};

static void pd10_uart_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);

    dc->user_creatable = false;
    dc->realize = pd10_uart_realize;
    dc->unrealize = pd10_uart_unrealize;
    dc->vmsd = &pd10_uart_vmstate;
    device_class_set_legacy_reset(dc, pd10_uart_reset);
}

static const TypeInfo pd10_uart_type = {
    .name = TYPE_PD10_UART,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(PD10UartState),
    .instance_init = pd10_uart_init,
    .instance_finalize = pd10_uart_finalize,
    .class_init = pd10_uart_class_init,
};

static void pd10_uart_register(void)
{
    type_register_static(&pd10_uart_type);
}
type_init(pd10_uart_register)
