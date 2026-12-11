/*
 * Host-test adapter for the real pd10-gpt.c and pd10-sysirq.c.
 * Only QEMU scheduling/QOM plumbing is replaced. This is not a QEMU build.
 */
#ifndef PD10_GPT_TEST_SHIM_H
#define PD10_GPT_TEST_SHIM_H
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <stdarg.h>

typedef uint64_t hwaddr;
#define HWADDR_PRIx PRIx64
#define NANOSECONDS_PER_SECOND 1000000000LL
#define QEMU_CLOCK_VIRTUAL 0
#define DEVICE_LITTLE_ENDIAN 0
#define LOG_UNIMP 1
#define TYPE_SYS_BUS_DEVICE "sys-bus-device"
#define MAX(a,b) ((a) > (b) ? (a) : (b))
#define MIN(a,b) ((a) < (b) ? (a) : (b))
typedef struct Object { int unused; } Object;
typedef struct DeviceState { int unused; } DeviceState;
typedef struct SysBusDevice { DeviceState parent; } SysBusDevice;
typedef struct MemoryRegion { int unused; } MemoryRegion;
typedef struct VMStateDescription {
    const char *name;
    bool unmigratable;
} VMStateDescription;
typedef struct DeviceClass {
    bool user_creatable;
    const VMStateDescription *vmsd;
} DeviceClass;
typedef DeviceClass ObjectClass;
typedef struct TypeInfo {
    const char *name;
    const char *parent;
    size_t instance_size;
    void (*instance_init)(Object *);
    void (*instance_finalize)(Object *);
    void (*class_init)(ObjectClass *, const void *);
} TypeInfo;
typedef struct MemoryRegionOps {
    uint64_t (*read)(void *, hwaddr, unsigned);
    void (*write)(void *, hwaddr, uint64_t, unsigned);
    int endianness;
    struct { unsigned min_access_size, max_access_size; } valid, impl;
} MemoryRegionOps;
#define OBJECT_DECLARE_SIMPLE_TYPE(T,C) \
    typedef struct T T; \
    static inline T *C(void *obj) { return (T *)obj; }
#define DEVICE(p) ((DeviceState *)(p))
#define SYS_BUS_DEVICE(p) ((SysBusDevice *)(p))
#define DEVICE_CLASS(p) ((DeviceClass *)(p))
#define type_init(fn) \
    static void (*const registration_##fn)(void) __attribute__((unused)) = fn;

typedef struct TestIRQ {
    int level;
    unsigned transitions;
} *qemu_irq;
static void qemu_set_irq(qemu_irq irq, int level)
{
    if (irq) {
        irq->transitions += irq->level != !!level;
        irq->level = !!level;
    }
}
static void sysbus_init_irq(SysBusDevice *dev, qemu_irq *irq)
{
    *irq = calloc(1, sizeof(**irq));
    assert(*irq);
}
static void qdev_init_gpio_out(DeviceState *dev, qemu_irq *out, unsigned count)
{
    for (unsigned i = 0; i < count; i++) {
        out[i] = calloc(1, sizeof(*out[i]));
        assert(out[i]);
    }
}
static void qdev_init_gpio_in(DeviceState *dev,
                             void (*fn)(void *, int, int), unsigned count) {}
static void memory_region_init_io(MemoryRegion *mr, Object *obj,
                                  const MemoryRegionOps *ops, void *opaque,
                                  const char *name, uint64_t size) {}
static void sysbus_init_mmio(SysBusDevice *dev, MemoryRegion *mr) {}
static void device_class_set_legacy_reset(DeviceClass *dc,
                                         void (*reset)(DeviceState *)) {}
static void type_register_static(const TypeInfo *info) {}
static unsigned test_unimplemented;
static void qemu_log_mask(int mask, const char *fmt, ...)
{
    test_unimplemented++;
}

typedef struct QEMUTimer {
    int64_t deadline;
    void (*callback)(void *);
    void *opaque;
    bool pending;
} QEMUTimer;
static int64_t test_now;
static QEMUTimer *test_timers[8];
static int64_t qemu_clock_get_ns(int clock) { return test_now; }
static QEMUTimer *timer_new_ns(int clock, void (*callback)(void *), void *opaque)
{
    QEMUTimer *t = calloc(1, sizeof(*t));
    assert(t);
    t->callback = callback;
    t->opaque = opaque;
    for (unsigned i = 0; i < 8; i++) {
        if (!test_timers[i]) {
            test_timers[i] = t;
            return t;
        }
    }
    abort();
}
static void timer_free(QEMUTimer *t)
{
    for (unsigned i = 0; i < 8; i++) {
        if (test_timers[i] == t) {
            test_timers[i] = NULL;
            free(t);
            return;
        }
    }
    abort();
}
static void timer_mod(QEMUTimer *t, int64_t deadline)
{
    t->deadline = deadline;
    t->pending = true;
}
static void timer_del(QEMUTimer *t) { t->pending = false; }
static uint64_t muldiv64(uint64_t a, uint32_t b, uint32_t c)
{
    return ((__uint128_t)a * b) / c;
}
static void test_step(int64_t delta)
{
    int64_t end = test_now + delta;
    unsigned callbacks = 0;
    for (;;) {
        QEMUTimer *next = NULL;
        for (unsigned i = 0; i < 8; i++) {
            QEMUTimer *t = test_timers[i];
            if (t && t->pending && t->deadline <= end &&
                (!next || t->deadline < next->deadline)) {
                next = t;
            }
        }
        if (!next) {
            break;
        }
        assert(++callbacks < 100000);
        assert(next->deadline >= test_now);
        test_now = next->deadline;
        next->pending = false;
        next->callback(next->opaque);
    }
    test_now = end;
}
#endif
