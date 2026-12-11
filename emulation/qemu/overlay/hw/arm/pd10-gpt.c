/*
 * MT6575 GPT subset consumed by Linux 5.19 timer-mediatek.c:
 * GPT1 clockevent, GPT2 32-bit clocksource, IRQ enable/status/ack.
 *
 * This is a functional virtual-time model. GPT3-6, power/clock gating,
 * suspend state and undocumented hardware timing are not implemented.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "qemu/osdep.h"
#include "qemu/host-utils.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "hw/irq.h"
#include "hw/sysbus.h"
#include "migration/vmstate.h"

#define TYPE_PD10_GPT "pd10-gpt"
OBJECT_DECLARE_SIMPLE_TYPE(PD10GPTState, PD10_GPT)

#define GPT_ENABLE   0x01
#define GPT_CLEAR    0x02
#define GPT_MODE     0x30
#define GPT_ONESHOT  0x00
#define GPT_REPEAT   0x10
#define GPT_FREERUN  0x30
#define GPT_CHANNELS 2

typedef struct PD10GPTChannel {
    PD10GPTState *parent;
    unsigned int index;
    QEMUTimer *timer;
    uint32_t control;
    uint32_t clock;
    uint32_t compare;
    uint32_t count_base;
    int64_t epoch_ns;
} PD10GPTChannel;

struct PD10GPTState {
    SysBusDevice parent_obj;
    MemoryRegion mmio;
    qemu_irq irq;
    uint32_t irq_enable;
    uint32_t irq_pending;
    PD10GPTChannel channel[GPT_CHANNELS];
};

static uint32_t pd10_gpt_rate(PD10GPTChannel *c)
{
    uint32_t source = (c->clock & 0x10) ? 32768 : 13000000;

    /* Only DIV1 and DIV2 are needed by the inspected driver contract. */
    return source >> (c->clock & 1);
}

static uint64_t pd10_gpt_period(PD10GPTChannel *c)
{
    return c->compare ? c->compare : (1ULL << 32);
}

static uint64_t pd10_gpt_raw_count(PD10GPTChannel *c, int64_t now)
{
    if (!(c->control & GPT_ENABLE)) {
        return c->count_base;
    }
    return c->count_base +
        muldiv64(MAX(now - c->epoch_ns, 0), pd10_gpt_rate(c),
                 NANOSECONDS_PER_SECOND);
}

static uint32_t pd10_gpt_count(PD10GPTChannel *c, int64_t now)
{
    uint64_t count = pd10_gpt_raw_count(c, now);
    uint64_t period = pd10_gpt_period(c);

    switch (c->control & GPT_MODE) {
    case GPT_REPEAT:
        return count % period;
    case GPT_ONESHOT:
        return MIN(count, period);
    default:
        return count;
    }
}

static void pd10_gpt_update_irq(PD10GPTState *s)
{
    qemu_set_irq(s->irq, !!(s->irq_enable & s->irq_pending));
}

static void pd10_gpt_sync(PD10GPTChannel *c, int64_t now)
{
    c->count_base = pd10_gpt_count(c, now);
    c->epoch_ns = now;
}

static void pd10_gpt_schedule(PD10GPTChannel *c)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    uint64_t raw, ticks, target, delay_ns, remainder;
    int64_t deadline;
    uint64_t period = pd10_gpt_period(c);
    uint32_t rate = pd10_gpt_rate(c);

    timer_del(c->timer);
    if (!(c->control & GPT_ENABLE) ||
        (c->control & GPT_MODE) == GPT_FREERUN ||
        (c->control & GPT_MODE) == 0x20) {
        return;
    }

    raw = pd10_gpt_raw_count(c, now);
    if ((c->control & GPT_MODE) == GPT_REPEAT) {
        target = (raw / period + 1) * period;
    } else {
        target = period;
    }
    if (target <= c->count_base) {
        timer_mod(c->timer, now + 1);
        return;
    }
    ticks = target - c->count_base;
    delay_ns = muldiv64(ticks, NANOSECONDS_PER_SECOND, rate);
    remainder = ((ticks % rate) * (NANOSECONDS_PER_SECOND % rate)) % rate;
    delay_ns += remainder != 0; /* ceil(), so an IRQ cannot precede compare */
    deadline = c->epoch_ns + (int64_t)delay_ns;
    timer_mod(c->timer, MAX(deadline, now + 1));
}

static void pd10_gpt_expire(void *opaque)
{
    PD10GPTChannel *c = opaque;
    PD10GPTState *s = c->parent;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    if (!(c->control & GPT_ENABLE)) {
        return;
    }
    if ((c->control & GPT_MODE) == GPT_ONESHOT) {
        c->count_base = c->compare;
        c->epoch_ns = now;
        c->control &= ~GPT_ENABLE;
    }
    s->irq_pending |= 1U << c->index;
    pd10_gpt_update_irq(s);
    pd10_gpt_schedule(c);
}

static uint64_t pd10_gpt_read(void *opaque, hwaddr offset, unsigned size)
{
    PD10GPTState *s = opaque;
    PD10GPTChannel *c;

    switch (offset) {
    case 0x00:
        return s->irq_enable;
    case 0x04:
        return s->irq_pending;
    case 0x08:
        return 0; /* W1C acknowledge has no storage/readback value */
    }
    if (offset >= 0x10 && offset < 0x30) {
        c = &s->channel[offset / 0x10 - 1];
        switch (offset & 0xf) {
        case 0x0:
            return c->control;
        case 0x4:
            return c->clock;
        case 0x8:
            return pd10_gpt_count(c, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
        case 0xc:
            return c->compare;
        }
    }
    qemu_log_mask(LOG_UNIMP, "pd10-gpt: unsupported read at 0x%" HWADDR_PRIx
                  "\n", offset);
    return 0;
}

static void pd10_gpt_write(void *opaque, hwaddr offset, uint64_t value,
                           unsigned size)
{
    PD10GPTState *s = opaque;
    PD10GPTChannel *c;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    switch (offset) {
    case 0x00:
        if (value & ~3U) {
            qemu_log_mask(LOG_UNIMP, "pd10-gpt: GPT3-6 IRQs unsupported\n");
        }
        s->irq_enable = value & 3;
        pd10_gpt_update_irq(s);
        return;
    case 0x04:
        return; /* read-only pending */
    case 0x08:
        s->irq_pending &= ~value;
        pd10_gpt_update_irq(s);
        return;
    }
    if (offset >= 0x10 && offset < 0x30) {
        c = &s->channel[offset / 0x10 - 1];
        /* Ignored writes must not alter counter phase or timer deadlines. */
        if ((offset & 0xf) == 0x8) {
            return;
        }
        if ((offset & 0xf) == 0x4 && (value & ~0x11U)) {
            qemu_log_mask(LOG_UNIMP,
                          "pd10-gpt: only SYS13M/RTC32K DIV1/DIV2 supported\n");
            return;
        }
        pd10_gpt_sync(c, now);
        switch (offset & 0xf) {
        case 0x0:
            if ((value & GPT_MODE) == 0x20) {
                qemu_log_mask(LOG_UNIMP, "pd10-gpt: mode 2 unsupported\n");
            }
            c->control = value & (GPT_MODE | GPT_ENABLE);
            if (value & GPT_CLEAR) {
                c->count_base = 0;
            }
            break;
        case 0x4:
            c->clock = value;
            break;
        case 0xc:
            c->compare = value;
            break;
        }
        pd10_gpt_schedule(c);
        return;
    }
    qemu_log_mask(LOG_UNIMP, "pd10-gpt: unsupported write at 0x%" HWADDR_PRIx
                  "\n", offset);
}

static const MemoryRegionOps pd10_gpt_ops = {
    .read = pd10_gpt_read,
    .write = pd10_gpt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
    .impl = { .min_access_size = 4, .max_access_size = 4 },
};

static void pd10_gpt_reset(DeviceState *dev)
{
    PD10GPTState *s = PD10_GPT(dev);
    unsigned int i;

    s->irq_enable = 0;
    s->irq_pending = 0;
    for (i = 0; i < GPT_CHANNELS; i++) {
        PD10GPTChannel *c = &s->channel[i];

        timer_del(c->timer);
        c->control = 0;
        c->clock = 0;
        c->compare = 0;
        c->count_base = 0;
        c->epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    }
    pd10_gpt_update_irq(s);
}

static void pd10_gpt_init(Object *obj)
{
    PD10GPTState *s = PD10_GPT(obj);
    unsigned int i;

    memory_region_init_io(&s->mmio, obj, &pd10_gpt_ops, s, TYPE_PD10_GPT, 0x80);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
    for (i = 0; i < GPT_CHANNELS; i++) {
        PD10GPTChannel *c = &s->channel[i];

        c->parent = s;
        c->index = i;
        c->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, pd10_gpt_expire, c);
    }
}

static void pd10_gpt_finalize(Object *obj)
{
    PD10GPTState *s = PD10_GPT(obj);
    unsigned int i;

    for (i = 0; i < GPT_CHANNELS; i++) {
        timer_free(s->channel[i].timer);
    }
}

static const VMStateDescription pd10_gpt_vmstate = {
    .name = TYPE_PD10_GPT,
    .unmigratable = true,
};

static void pd10_gpt_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);

    dc->user_creatable = false;
    dc->vmsd = &pd10_gpt_vmstate;
    device_class_set_legacy_reset(dc, pd10_gpt_reset);
}

static const TypeInfo pd10_gpt_type = {
    .name = TYPE_PD10_GPT,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(PD10GPTState),
    .instance_init = pd10_gpt_init,
    .instance_finalize = pd10_gpt_finalize,
    .class_init = pd10_gpt_class_init,
};

static void pd10_gpt_register(void)
{
    type_register_static(&pd10_gpt_type);
}
type_init(pd10_gpt_register)
