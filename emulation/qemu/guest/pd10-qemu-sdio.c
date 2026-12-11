// SPDX-License-Identifier: GPL-2.0-only
/* Actual Linux SDIO client for the explicit QEMU transport laboratory.
 * It executes no radio firmware, creates no wlan0 and never claims RF/AP
 * connectivity. The host driver and protocol header are production sources.
 */
#ifdef PD10_SDIO_HOST_TEST
#include "sdio-test-shim.h"
#else
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/mmc/card.h>
#include <linux/mmc/sdio_func.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>
#endif
#include "pd10-mt6620-proto.h"

#define LAB_WCIR 0x00
#define LAB_WHISR 0x10
#define LAB_WTSR0 0x20
#define LAB_WTSR1 0x24
#define LAB_READY BIT(21)
#define LAB_RX0 BIT(1)
#define LAB_TX BIT(0)
#define LAB_CREDITS 8
#define LAB_RUNTIME_MAX 768

static char lab_result[256] = "WAIT";
module_param_string(result, lab_result, sizeof(lab_result), 0444);
MODULE_PARM_DESC(result, "Read-only result of the actual SDIO client, no RF validation");

struct pd10_lab_sdio {
    struct sdio_func *func;
    struct completion irq_done;
    const char *phase;
    unsigned int credits, ownership, fw_bytes, fw_chunks, ready;
    unsigned int tx_count, rx_count, irq_count, logical, wire;
    int irq_error;
    bool enabled, irq_claimed;
    u8 packet[PD10_FW_WIRE];
    u8 chunk[PD10_FW_CHUNK];
    u8 expected[LAB_RUNTIME_MAX], received[LAB_RUNTIME_MAX];
};

static int lab_write32(struct sdio_func *func, unsigned int reg, u32 value)
{
    int error;
    sdio_writel(func, value, reg, &error);
    return error;
}

static int lab_wait_credit(struct pd10_lab_sdio *lab)
{
    unsigned long deadline = jiffies + msecs_to_jiffies(1000);
    int error;
    while (!lab->credits) {
        u32 value = sdio_readl(lab->func, LAB_WTSR0, &error);
        if (error)
            return error;
        (void)sdio_readl(lab->func, LAB_WTSR1, &error);
        if (error)
            return error;
        if ((value & 255) > LAB_CREDITS)
            return -EPROTO;
        lab->credits = value & 255;
        if (!lab->credits) {
            if (time_after_eq(jiffies, deadline))
                return -ETIMEDOUT;
            msleep(5);
        }
    }
    lab->credits--;
    return 0;
}

static int lab_send(struct pd10_lab_sdio *lab, u8 *bytes, unsigned int length)
{
    int error = lab_wait_credit(lab);
    if (error)
        return error;
    return sdio_writesb(lab->func, PD10_FW_WTDR0, bytes, length);
}

static int lab_wait_ack(struct pd10_lab_sdio *lab, u8 sequence)
{
    unsigned long deadline = jiffies + msecs_to_jiffies(1200);
    int error;
    do {
        u32 length = sdio_readl(lab->func, PD10_FW_WRPLR, &error);
        if (error)
            return error;
        if (length & 0xffff) {
            if ((length & 0xffff) != 8)
                return -EPROTO;
            error = sdio_readsb(lab->func, lab->packet, PD10_FW_WRDR0, 8);
            if (error)
                return error;
            return pd10_fw_ack_ok(lab->packet, 8, sequence) ? 0 : -EPROTO;
        }
        msleep(5);
    } while (time_before(jiffies, deadline));
    return -ETIMEDOUT;
}

static int lab_firmware(struct pd10_lab_sdio *lab)
{
    unsigned long deadline = jiffies + msecs_to_jiffies(45000);
    unsigned int offset, length, count, i;
    u8 sequence = 1;
    int error;
    u32 value;

    lab->phase = "firmware-config";
    error = lab_write32(lab->func, PD10_FW_WHCR, 0); /* read-clear status */
    if (error)
        return error;
    error = lab_write32(lab->func, PD10_FW_WHIER, 0xffffff0fU);
    if (error)
        return error;
    error = lab_write32(lab->func, PD10_FW_WHLPCR, BIT(1)); /* IRQ gate off */
    if (error)
        return error;

    for (offset = 0; offset < PD10_FW_SIZE; offset += count, sequence++) {
        if (time_after_eq(jiffies, deadline))
            return -ETIMEDOUT;
        count = pd10_fw_chunk_len(offset);
        /* Explicitly synthetic bytes, not a radio firmware image. */
        for (i = 0; i < count; i++)
            lab->chunk[i] = (u8)((offset + i) * 37U + 0x5aU);
        length = pd10_fw_download(lab->packet, lab->chunk, offset, sequence);
        if (!length)
            return -EINVAL;
        lab->phase = "firmware-tx";
        error = lab_send(lab, lab->packet, length);
        if (error)
            return error;
        lab->phase = "firmware-ack";
        error = lab_wait_ack(lab, sequence);
        if (error)
            return error;
        lab->fw_bytes += count;
        lab->fw_chunks++;
        cond_resched();
    }
    lab->phase = "firmware-start";
    length = pd10_fw_start(lab->packet, sequence);
    if (!length)
        return -EINVAL;
    error = lab_send(lab, lab->packet, length);
    if (error)
        return error;
    lab->phase = "firmware-ready";
    deadline = jiffies + msecs_to_jiffies(3000);
    do {
        value = sdio_readl(lab->func, LAB_WCIR, &error);
        if (error)
            return error;
        if (value & LAB_READY) {
            lab->ready = 1;
            return 0;
        }
        msleep(10);
    } while (time_before(jiffies, deadline));
    return -ETIMEDOUT;
}

static void lab_runtime_packet(struct pd10_lab_sdio *lab, unsigned int logical, u8 sequence)
{
    unsigned int i;
    lab->logical = logical;
    lab->wire = logical > PD10_FW_BLOCK ? ALIGN(logical, PD10_FW_BLOCK) : ALIGN(logical, 4);
    memset(lab->expected, 0, sizeof(lab->expected));
    lab->expected[0] = logical;
    lab->expected[1] = logical >> 8;
    lab->expected[4] = 0xfe; /* reserved, explicit lab loopback command */
    lab->expected[5] = sequence;
    memcpy(lab->expected + 8, "PD10LAB", 8); /* includes NUL */
    for (i = 16; i < logical; i++)
        lab->expected[i] = (u8)(i * 13 + sequence);
}

static int lab_receive(struct pd10_lab_sdio *lab)
{
    int error;
    u32 length = sdio_readl(lab->func, PD10_FW_WRPLR, &error);
    if (error)
        return error;
    if ((length & 0xffff) != lab->logical || (length >> 16))
        return -EPROTO;
    memset(lab->received, 0xcc, sizeof(lab->received));
    error = sdio_readsb(lab->func, lab->received, PD10_FW_WRDR0, lab->wire);
    if (error)
        return error;
    if (memcmp(lab->received, lab->expected, lab->wire))
        return -EILSEQ;
    lab->rx_count++;
    return 0;
}

static void lab_irq(struct sdio_func *func)
{
    struct pd10_lab_sdio *lab = sdio_get_drvdata(func);
    int error;
    u32 status = sdio_readl(func, LAB_WHISR, &error);
    /* Linux SDIO core has already claimed the host for this callback. */
    if (error) {
        lab->irq_error = error;
        complete(&lab->irq_done);
        return;
    }
    if (status & LAB_RX0) {
        lab->irq_error = lab_receive(lab);
        if (!lab->irq_error)
            lab->irq_count++;
        complete(&lab->irq_done);
    }
}

static int lab_runtime(struct pd10_lab_sdio *lab)
{
    unsigned long deadline;
    u32 length;
    int error;
    lab->phase = "runtime-polled-tx";
    lab_runtime_packet(lab, 93, 0xa1);
    error = lab_send(lab, lab->expected, lab->wire);
    if (error)
        return error;
    lab->tx_count++;
    lab->phase = "runtime-polled-rx";
    deadline = jiffies + msecs_to_jiffies(1200);
    do {
        length = sdio_readl(lab->func, PD10_FW_WRPLR, &error);
        if (error)
            return error;
        if (length & 0xffff)
            break;
        msleep(5);
    } while (time_before(jiffies, deadline));
    if (!(length & 0xffff))
        return -ETIMEDOUT;
    error = lab_receive(lab);
    if (error)
        return error;

    lab->phase = "runtime-irq-setup";
    (void)sdio_readl(lab->func, LAB_WHISR, &error); /* clear old latched status */
    if (error)
        return error;
    error = lab_write32(lab->func, PD10_FW_WHIER, LAB_RX0 | LAB_TX);
    if (error)
        return error;
    error = sdio_claim_irq(lab->func, lab_irq);
    if (error)
        return error;
    lab->irq_claimed = true;
    error = lab_write32(lab->func, PD10_FW_WHLPCR, BIT(0));
    if (error)
        return error;
    lab->phase = "runtime-irq-tx";
    lab_runtime_packet(lab, 600, 0xa2);
    error = lab_send(lab, lab->expected, lab->wire);
    if (error)
        return error;
    lab->tx_count++;
    lab->phase = "runtime-irq-rx";
    /* The unchanged host has no MMC_CAP_SDIO_IRQ. Its real Linux SDIO
     * polling thread must read CCCR INTx and invoke the registered handler. */
    sdio_release_host(lab->func);
    if (!wait_for_completion_timeout(&lab->irq_done, msecs_to_jiffies(1500)))
        error = -ETIMEDOUT;
    else
        error = lab->irq_error;
    sdio_claim_host(lab->func);
    if (!error && (lab->tx_count != 2 || lab->rx_count != 2 || lab->irq_count != 1))
        error = -EPROTO;
    return error;
}

static int pd10_lab_sdio_probe(struct sdio_func *func, const struct sdio_device_id *id)
{
    struct pd10_lab_sdio *lab;
    unsigned long deadline;
    int error = 0, cleanup = 0, step;
    u32 cir;
    u8 owner;
    (void)id;
    if (!of_machine_is_compatible("yecon,pd10-qemu-lab") || func->num != 1)
        return -ENODEV;
    lab = devm_kzalloc(&func->dev, sizeof(*lab), GFP_KERNEL);
    if (!lab) {
        kernel_param_lock(THIS_MODULE);
        strscpy(lab_result, "FAIL phase=allocation errno=-12", sizeof(lab_result));
        kernel_param_unlock(THIS_MODULE);
        return -ENOMEM;
    }
    lab->func = func;
    lab->phase = "enable";
    lab->credits = LAB_CREDITS;
    init_completion(&lab->irq_done);
    sdio_set_drvdata(func, lab);
    sdio_claim_host(func);
    error = sdio_enable_func(func);
    if (error)
        goto out;
    lab->enabled = true;
    lab->phase = "block-size";
    error = sdio_set_block_size(func, PD10_FW_BLOCK);
    if (error)
        goto out;
    if (!func->card->cccr.multi_block || func->cur_blksize != PD10_FW_BLOCK) {
        error = -EPROTO;
        goto out;
    }
    lab->phase = "identity";
    cir = sdio_readl(func, LAB_WCIR, &error);
    if (error)
        goto out;
    if ((cir & 0xffff) != 0x6620 || ((cir >> 16) & 15) != 1 || (cir & LAB_READY)) {
        error = -ENODEV;
        goto out;
    }
    lab->phase = "ownership";
    /* Exercise the same byte CMD52 ownership path used by the vendor STA. */
    sdio_writeb(func, 2, PD10_FW_WHLPCR + 1, &error);
    if (error)
        goto out;
    deadline = jiffies + msecs_to_jiffies(1000);
    do {
        owner = sdio_readb(func, PD10_FW_WHLPCR + 1, &error);
        if (error)
            goto out;
        if (owner & 1)
            break;
        msleep(10);
    } while (time_before(jiffies, deadline));
    if (!(owner & 1)) {
        error = -ETIMEDOUT;
        goto out;
    }
    lab->ownership = 1;
    error = lab_firmware(lab);
    if (!error)
        error = lab_runtime(lab);
out:
    if (lab->irq_claimed) {
        step = sdio_release_irq(func);
        if (step && !cleanup)
            cleanup = step;
    }
    if (lab->enabled) {
        step = lab_write32(func, PD10_FW_WHLPCR, BIT(1));
        if (step && !cleanup)
            cleanup = step;
        sdio_writeb(func, 1, PD10_FW_WHLPCR + 1, &step);
        if (step && !cleanup)
            cleanup = step;
        step = sdio_disable_func(func);
        if (step && !cleanup)
            cleanup = step;
    }
    sdio_release_host(func);
    if (!error && cleanup) {
        error = cleanup;
        lab->phase = "cleanup";
    }
    kernel_param_lock(THIS_MODULE);
    snprintf(lab_result, sizeof(lab_result),
             "%s phase=%s errno=%d ownership=%u fw_bytes=%u fw_chunks=%u ready=%u tx=%u rx=%u irq=%u cleanup=%d",
             error ? "FAIL" : "PASS", error ? lab->phase : "complete", error,
             lab->ownership, lab->fw_bytes, lab->fw_chunks, lab->ready,
             lab->tx_count, lab->rx_count, lab->irq_count, cleanup);
    kernel_param_unlock(THIS_MODULE);
    dev_info(&func->dev, "%s; synthetic HIF transport only, no firmware execution or RF\n", lab_result);
    if (error)
        sdio_set_drvdata(func, NULL);
    return error;
}

static void pd10_lab_sdio_remove(struct sdio_func *func)
{
    sdio_set_drvdata(func, NULL); /* IRQ/function were already released by probe. */
}

static const struct sdio_device_id pd10_lab_sdio_ids[] = {
    { SDIO_DEVICE(0x037a, 0x020a) }, { }
};
MODULE_DEVICE_TABLE(sdio, pd10_lab_sdio_ids);
static struct sdio_driver pd10_lab_sdio_driver = {
    .name = "pd10-qemu-sdio-lab", .id_table = pd10_lab_sdio_ids,
    .probe = pd10_lab_sdio_probe, .remove = pd10_lab_sdio_remove,
};
module_sdio_driver(pd10_lab_sdio_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("PD10 QEMU synthetic MT6620 SDIO transport client, no WLAN/RF");
