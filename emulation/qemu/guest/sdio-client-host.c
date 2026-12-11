/* SPDX-License-Identifier: GPL-2.0-only */
/* Native unit execution of the actual lab client against the actual pure-C
 * HIF model. SDIO API plumbing below is explicit and is not Linux MMC core. */
#define PD10_SDIO_HOST_TEST
#include "pd10-qemu-sdio.c"
#include "pd10-mt6620.h"

unsigned long jiffies;
static PD10MT6620 model;
static struct sdio_func *active_func;
static void *allocation;
static bool claimed, compatible = true;
static unsigned int byte_transfers, block_transfers, irq_dispatches;
static u8 firmware_snapshot[PD10_FW_SIZE];
static unsigned int snapshot_bytes;

static int r5_error(u32 value)
{
    if (value & PD10_MT6620_R5_CRC) return -EILSEQ;
    if (value & PD10_MT6620_R5_ILLEGAL) return -EOPNOTSUPP;
    if (value & PD10_MT6620_R5_ERROR) return -EIO;
    if (value & PD10_MT6620_R5_FUNCTION) return -EINVAL;
    if (value & PD10_MT6620_R5_RANGE) return -ERANGE;
    return 0;
}
static int direct(bool write, unsigned int function, unsigned int reg, u8 *value)
{
    u32 result;
    assert(claimed);
    result = pd10_mt6620_cmd52(&model, (write ? BIT(31) : 0) | (function << 28) |
                             (reg << 9) | (write ? *value : 0));
    if (!r5_error(result)) *value = result & 255;
    return r5_error(result);
}
bool of_machine_is_compatible(const char *value)
{
    return compatible && !strcmp(value, "yecon,pd10-qemu-lab");
}
void *devm_kzalloc(struct device *device, size_t bytes, int flags)
{
    (void)device; (void)flags;
    assert(!allocation);
    allocation = calloc(1, bytes);
    return allocation;
}
void sdio_claim_host(struct sdio_func *func) { (void)func; assert(!claimed); claimed = true; }
void sdio_release_host(struct sdio_func *func) { (void)func; assert(claimed); claimed = false; }
int sdio_enable_func(struct sdio_func *func)
{
    u8 value = BIT(func->num);
    int error = direct(true, 0, 2, &value);
    if (!error) error = direct(false, 0, 3, &value);
    return error ? error : ((value & BIT(func->num)) ? 0 : -ETIMEDOUT);
}
int sdio_disable_func(struct sdio_func *func)
{
    u8 value = 0;
    (void)func;
    /* Disabling function 1 resets the model's RAM. Capture actual accepted
     * bytes before that real cleanup operation, not after reset. */
    snapshot_bytes = model.firmware_received;
    memcpy(firmware_snapshot, model.firmware_image, sizeof(firmware_snapshot));
    return direct(true, 0, 2, &value);
}
int sdio_set_block_size(struct sdio_func *func, unsigned int size)
{
    u8 value = size & 255;
    int error = direct(true, 0, func->num * 256 + 0x10, &value);
    value = size >> 8;
    if (!error) error = direct(true, 0, func->num * 256 + 0x11, &value);
    if (!error) func->cur_blksize = size;
    return error;
}
u8 sdio_readb(struct sdio_func *func, unsigned int reg, int *error)
{
    u8 value = 0;
    *error = direct(false, func->num, reg, &value);
    return value;
}
void sdio_writeb(struct sdio_func *func, u8 value, unsigned int reg, int *error)
{
    *error = direct(true, func->num, reg, &value);
}
static int extended(struct sdio_func *func, bool write, unsigned int reg,
                    bool increment, u8 *data, unsigned int length)
{
    assert(claimed);
    if (length > func->cur_blksize) {
        assert(length % func->cur_blksize == 0);
        block_transfers++;
    } else byte_transfers++;
    return r5_error(pd10_mt6620_cmd53(&model, write, func->num, reg, increment, data, length));
}
u32 sdio_readl(struct sdio_func *func, unsigned int reg, int *error)
{
    u8 bytes[4] = {0};
    *error = extended(func, false, reg, true, bytes, 4);
    return pd10_fw_get32(bytes);
}
void sdio_writel(struct sdio_func *func, u32 value, unsigned int reg, int *error)
{
    u8 bytes[4]; pd10_fw_put32(bytes, value);
    *error = extended(func, true, reg, true, bytes, 4);
}
int sdio_writesb(struct sdio_func *func, unsigned int reg, void *bytes, int length)
{
    return extended(func, true, reg, false, bytes, length);
}
int sdio_readsb(struct sdio_func *func, void *bytes, unsigned int reg, int length)
{
    return extended(func, false, reg, false, bytes, length);
}
int sdio_claim_irq(struct sdio_func *func, sdio_irq_handler_t handler)
{
    u8 value = BIT(func->num) | 1;
    int error = direct(true, 0, 4, &value);
    if (!error) func->irq_handler = handler;
    return error;
}
int sdio_release_irq(struct sdio_func *func)
{
    u8 value = 0;
    func->irq_handler = NULL;
    return direct(true, 0, 4, &value);
}
unsigned long wait_for_completion_timeout(struct completion *completion, unsigned long timeout)
{
    unsigned long until = jiffies + timeout;
    assert(!claimed);
    while (!completion->done && jiffies < until) {
        if (active_func->irq_handler && pd10_mt6620_irq_pending(&model)) {
            u8 pending = 0;
            sdio_claim_host(active_func);
            assert(!direct(false, 0, 5, &pending));
            if (pending & BIT(active_func->num)) {
                irq_dispatches++;
                active_func->irq_handler(active_func);
            }
            sdio_release_host(active_func);
        }
        jiffies++;
    }
    return completion->done ? 1 : 0;
}

static void run(const char *fault, bool loopback)
{
    struct mmc_card card = { .cccr = { .multi_block = true } };
    struct sdio_func func = { .card = &card, .num = 1 };
    int error;
    pd10_mt6620_reset(&model);
    assert(pd10_mt6620_set_fault(&model, fault));
    pd10_mt6620_set_lab_loopback(&model, loopback);
    active_func = &func;
    claimed = false;
    jiffies = byte_transfers = block_transfers = irq_dispatches = 0;
    snapshot_bytes = 0;
    strcpy(lab_result, "WAIT");
    error = pd10_lab_sdio_probe(&func, &pd10_lab_sdio_ids[0]);
    assert(!claimed && !func.irq_handler);
    if (!strcmp(fault, "none") && loopback) {
        assert(!error);
        assert(!strcmp(lab_result, "PASS phase=complete errno=0 ownership=1 fw_bytes=159280 fw_chunks=78 ready=1 tx=2 rx=2 irq=1 cleanup=0"));
        assert(byte_transfers && block_transfers && irq_dispatches == 1);
        assert(snapshot_bytes == PD10_FW_SIZE);
        for (unsigned int i = 0; i < PD10_FW_SIZE; i++)
            assert(firmware_snapshot[i] == (u8)(i * 37U + 0x5aU));
        pd10_lab_sdio_remove(&func);
    } else {
        assert(error < 0 && !strncmp(lab_result, "FAIL ", 5));
        if (!strcmp(fault, "ownership-timeout"))
            assert(!strcmp(lab_result, "FAIL phase=ownership errno=-110 ownership=0 fw_bytes=0 fw_chunks=0 ready=0 tx=0 rx=0 irq=0 cleanup=0"));
        if (!strcmp(fault, "fw-no-ready"))
            assert(!strcmp(lab_result, "FAIL phase=firmware-ready errno=-110 ownership=1 fw_bytes=159280 fw_chunks=78 ready=0 tx=0 rx=0 irq=0 cleanup=0"));
    }
    assert(!func.dev.driver_data);
    free(allocation); allocation = NULL;
    printf("PASS native SDIO-client/model unit: fault=%s loopback=%u; %s (not Linux/QEMU/RF)\n",
           fault, loopback, lab_result);
}
int main(void)
{
    run("none", true);
    run("ownership-timeout", true);
    run("fw-no-ready", true);
    run("fw-bad-ack", true);
    run("fw-drop-ack", true);
    run("tx-no-credit", true);
    run("rx-truncated", true);
    run("cmd53-crc", true);
    run("none", false);
    return 0;
}
