/* SPDX-License-Identifier: GPL-2.0-only */
/* Host-unit plumbing for the actual lab SDIO client. This is not Linux SDIO
 * core, a QEMU run, ARM execution or RF validation. Those remain CI gates. */
#ifndef PD10_SDIO_TEST_SHIM_H
#define PD10_SDIO_TEST_SHIM_H
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef uint8_t u8;
typedef uint32_t u32;
#define BIT(n) (1U << (n))
#define ALIGN(v,a) (((v) + (a) - 1) & ~((a) - 1))
#define GFP_KERNEL 0
#define THIS_MODULE NULL
#define module_param_string(...)
#define MODULE_PARM_DESC(...)
#define MODULE_DESCRIPTION(...)
#define MODULE_LICENSE(...)
#define MODULE_DEVICE_TABLE(...)
#define module_sdio_driver(driver) static const void *const driver_reference __attribute__((unused)) = &(driver)
#define dev_info(dev, ...) ((void)(dev))

struct device { void *driver_data; };
struct mmc_card { struct { bool multi_block; } cccr; };
struct sdio_func;
typedef void (*sdio_irq_handler_t)(struct sdio_func *);
struct sdio_func {
    struct device dev;
    struct mmc_card *card;
    unsigned int num, cur_blksize;
    sdio_irq_handler_t irq_handler;
};
struct sdio_device_id { unsigned int vendor, device, class; };
#define SDIO_DEVICE(v,d) .vendor=(v), .device=(d), .class=0
struct sdio_driver {
    const char *name;
    const struct sdio_device_id *id_table;
    int (*probe)(struct sdio_func *, const struct sdio_device_id *);
    void (*remove)(struct sdio_func *);
};
struct completion { bool done; };
#define sdio_get_drvdata(f) ((f)->dev.driver_data)
#define sdio_set_drvdata(f,d) ((f)->dev.driver_data=(d))
extern unsigned long jiffies;
#define msecs_to_jiffies(ms) ((unsigned long)(ms))
#define time_after_eq(a,b) ((long)((a)-(b)) >= 0)
#define time_before(a,b) ((long)((a)-(b)) < 0)
static inline void msleep(unsigned int ms) { jiffies += ms; }
static inline void cond_resched(void) { }
static inline void init_completion(struct completion *c) { c->done = false; }
static inline void complete(struct completion *c) { c->done = true; }
static inline void kernel_param_lock(void *module) { (void)module; }
static inline void kernel_param_unlock(void *module) { (void)module; }
static inline ssize_t strscpy(char *to, const char *from, size_t n)
{
    size_t length = strlen(from);
    assert(n);
    memcpy(to, from, length < n ? length : n - 1);
    to[length < n ? length : n - 1] = 0;
    return length < n ? (ssize_t)length : -E2BIG;
}
bool of_machine_is_compatible(const char *compatible);
void *devm_kzalloc(struct device *device, size_t bytes, int flags);
void sdio_claim_host(struct sdio_func *func);
void sdio_release_host(struct sdio_func *func);
int sdio_enable_func(struct sdio_func *func);
int sdio_disable_func(struct sdio_func *func);
int sdio_set_block_size(struct sdio_func *func, unsigned int size);
u8 sdio_readb(struct sdio_func *func, unsigned int reg, int *error);
void sdio_writeb(struct sdio_func *func, u8 value, unsigned int reg, int *error);
u32 sdio_readl(struct sdio_func *func, unsigned int reg, int *error);
void sdio_writel(struct sdio_func *func, u32 value, unsigned int reg, int *error);
int sdio_writesb(struct sdio_func *func, unsigned int reg, void *bytes, int length);
int sdio_readsb(struct sdio_func *func, void *bytes, unsigned int reg, int length);
int sdio_claim_irq(struct sdio_func *func, sdio_irq_handler_t handler);
int sdio_release_irq(struct sdio_func *func);
unsigned long wait_for_completion_timeout(struct completion *completion, unsigned long timeout);
#endif
