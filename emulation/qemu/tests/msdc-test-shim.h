/* QEMU plumbing adapter for host tests of the actual MSDC model C.
 * This is deliberately not presented as a QEMU ABI/build verification. */
#ifndef PD10_MSDC_TEST_SHIM_H
#define PD10_MSDC_TEST_SHIM_H
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <inttypes.h>
#include <errno.h>
#include <unistd.h>
#define MIN(a,b) ((a)<(b)?(a):(b))
#define ARRAY_SIZE(x) (sizeof(x)/sizeof((x)[0]))
#define DEVICE_LITTLE_ENDIAN 0
#define QEMU_CLOCK_VIRTUAL 0
#define LOG_UNIMP 1
#define LOG_GUEST_ERROR 2
#define TYPE_SYS_BUS_DEVICE "sysbus"
#define HWADDR_PRIx PRIx64
typedef uint64_t hwaddr;
typedef struct Object { int unused; } Object;
typedef struct DeviceState { int unused; } DeviceState;
typedef struct SysBusDevice { DeviceState parent; } SysBusDevice;
typedef struct MemoryRegion { int unused; } MemoryRegion;
typedef struct Error { char message[512]; } Error;
typedef struct VMStateDescription { const char *name; bool unmigratable; } VMStateDescription;
typedef struct DeviceClass {
    const char *desc;
    bool user_creatable;
    const VMStateDescription *vmsd;
    void (*realize)(DeviceState *, Error **);
} DeviceClass;
typedef DeviceClass ObjectClass;
typedef struct TypeInfo {
    const char *name, *parent;
    size_t instance_size;
    void (*instance_init)(Object *), (*instance_finalize)(Object *);
    void (*class_init)(ObjectClass *, const void *);
} TypeInfo;
typedef struct MemoryRegionOps {
    uint64_t (*read)(void *, hwaddr, unsigned);
    void (*write)(void *, hwaddr, uint64_t, unsigned);
    int endianness;
    struct { unsigned min_access_size, max_access_size; } valid, impl;
} MemoryRegionOps;
typedef struct Property { int unused; } Property;
#define OBJECT_DECLARE_SIMPLE_TYPE(T,C) typedef struct T T; \
    static inline T *C(void *obj) { return (T *)obj; }
#define SYS_BUS_DEVICE(x) ((SysBusDevice *)(x))
#define DEVICE_CLASS(x) ((DeviceClass *)(x))
#define DEFINE_PROP_BOOL(...) {0}
#define DEFINE_PROP_DRIVE(...) {0}
#define DEFINE_PROP_STRING(...) {0}
#define type_init(fn) static void (*const registration_##fn)(void) __attribute__((unused)) = fn;
#define g_malloc0(n) calloc(1,n)
#define g_free(p) free(p)
#define g_clear_pointer(pp,fn) do { if (*(pp)) fn(*(pp)); *(pp)=NULL; } while (0)
typedef int *qemu_irq;
static void qemu_set_irq(qemu_irq irq, int level) { if (irq) *irq=!!level; }
static void sysbus_init_irq(SysBusDevice *dev, qemu_irq *irq) { *irq=calloc(1,sizeof(int)); assert(*irq); }
static void memory_region_init_io(MemoryRegion *mr, Object *obj, const MemoryRegionOps *ops,
                                 void *opaque, const char *name, uint64_t size) {}
static void sysbus_init_mmio(SysBusDevice *dev, MemoryRegion *mr) {}
static void device_class_set_legacy_reset(DeviceClass *dc, void (*reset)(DeviceState *)) {}
static void device_class_set_props(DeviceClass *dc, const Property *p) {}
static void type_register_static(const TypeInfo *info) {}
static void qemu_log_mask(int mask, const char *fmt, ...) {}
static void error_setg(Error **errp, const char *fmt, ...)
{
    va_list ap; assert(errp); *errp=calloc(1,sizeof(**errp)); assert(*errp);
    va_start(ap,fmt); vsnprintf((*errp)->message,sizeof((*errp)->message),fmt,ap); va_end(ap);
}
static uint32_t ldl_be_p(const uint8_t *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static void stl_be_p(uint8_t *p,uint32_t v) { for(unsigned i=0;i<4;i++) p[i]=v>>(24-8*i); }
static void stl_le_p(uint8_t *p,uint32_t v) { for(unsigned i=0;i<4;i++) p[i]=v>>(8*i); }
typedef struct BlockBackend { FILE *file; int64_t length; bool writable, fail_read, fail_write; } BlockBackend;
#define BLK_PERM_CONSISTENT_READ 1
#define BLK_PERM_WRITE 2
#define BLK_PERM_ALL 3
static bool blk_is_inserted(BlockBackend *b) { return b && b->file; }
static int64_t blk_getlength(BlockBackend *b) { return b->length; }
static bool blk_supports_write_perm(BlockBackend *b) { return b->writable; }
static int blk_set_perm(BlockBackend *b,uint64_t p,uint64_t shared,Error **err) { return 0; }
static int blk_pread(BlockBackend *b,int64_t off,int64_t n,void *buf,int flags)
{
    if(b->fail_read || off<0 || n<0 || off>b->length || n>b->length-off) return -EIO;
    if(fseeko(b->file,off,SEEK_SET)) return -EIO;
    return fread(buf,1,n,b->file)==(size_t)n ? 0 : -EIO;
}
static int blk_pwrite(BlockBackend *b,int64_t off,int64_t n,const void *buf,int flags)
{
    if(!b->writable || b->fail_write || off<0 || n<0 || off>b->length || n>b->length-off) return -EIO;
    if(fseeko(b->file,off,SEEK_SET)) return -EIO;
    return fwrite(buf,1,n,b->file)==(size_t)n ? 0 : -EIO;
}
static int blk_flush(BlockBackend *b) { return fflush(b->file) ? -EIO : 0; }
typedef struct QEMUTimer { int64_t deadline; void (*callback)(void *); void *opaque; bool pending; } QEMUTimer;
static QEMUTimer *timers[8];
static int64_t now;
static int64_t qemu_clock_get_ns(int clock) { return now; }
static QEMUTimer *timer_new_ns(int clock,void(*cb)(void *),void *opaque)
{
    QEMUTimer *t=calloc(1,sizeof(*t)); assert(t); t->callback=cb; t->opaque=opaque;
    for(unsigned i=0;i<ARRAY_SIZE(timers);i++) if(!timers[i]) { timers[i]=t; return t; }
    abort();
}
static void timer_free(QEMUTimer *t)
{
    for(unsigned i=0;i<ARRAY_SIZE(timers);i++) if(timers[i]==t) { timers[i]=NULL; free(t); return; }
    abort();
}
static void timer_del(QEMUTimer *t) { t->pending=false; }
static void timer_mod(QEMUTimer *t,int64_t when) { t->deadline=when; t->pending=true; }
static bool timer_pending(QEMUTimer *t) { return t->pending; }
static void step(int64_t delta)
{
    int64_t end=now+delta; unsigned budget=10000;
    for(;;) {
        QEMUTimer *t=NULL;
        for(unsigned i=0;i<ARRAY_SIZE(timers);i++)
            if(timers[i] && timers[i]->pending && timers[i]->deadline<=end &&
               (!t || timers[i]->deadline<t->deadline)) t=timers[i];
        if(!t) break;
        assert(budget-- && t->deadline>=now); now=t->deadline; t->pending=false; t->callback(t->opaque);
    }
    now=end;
}
#endif
