/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PD10/MT6575 MSDC software-contract prototype for QEMU 10.1.
 *
 * This is an independently implemented PIO host + test card, not a physical
 * timing model. Register/command contracts come from pd10-msdc-pio.c and
 * pd10-extra-mmc.c. Delays below are deterministic test delays, not measured
 * MediaTek timings. SDIO function 1 is an optional MT6620 HIF model;
 * no boot/RPMB access, erase, DMA, RF or migration.
 *
 * The drive is USER-ONLY: block N maps to byte N*512 in the backend. eMMC
 * reports the observed PD10 geometry but has an explicitly synthetic CID.
 * SDHC permits small synthetic test images in units of 512 KiB. No image is
 * created or resized, and no missing data is synthesized on an I/O failure.
 *
 * Faults (one shot per machine reset, except clock-timeout):
 * cmd-timeout: first CMD17/18 times out before a card transfer starts.
 * read-crc: first CMD17/18 raises DATCRC on its final RX FIFO access.
 * short-read: first CMD17/18 supplies half its payload, then XFER_COMPL.
 * cmd12-busy: first STOP of a multiblock transfer keeps DAT0 low until CMD0.
 * clock-timeout: CKSTB never sets. Controller reset does not rearm faults.
 * sd-stop-range: first fully drained, valid SD CMD18 reports OUT_OF_RANGE
 * on CMD12, with normal busy release. This reproduces a recorded protocol
 * status, not card stream timing or an invalid requested address range.
 */
#include "qemu/osdep.h"
#include "hw/sysbus.h"
#include "hw/irq.h"
#include "hw/qdev-properties.h"
#include "hw/qdev-properties-system.h"
#include "system/block-backend.h"
#include "migration/vmstate.h"
#include "qapi/error.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qemu/bswap.h"
#include "pd10-mt6620.h"

#define TYPE_PD10_MSDC "pd10-msdc"
OBJECT_DECLARE_SIMPLE_TYPE(PD10MSDCState, PD10_MSDC)

enum {
    CFG = 0x00, IOCON = 0x04, PS = 0x08, INT = 0x0c, INTEN = 0x10,
    FIFOCS = 0x14, TXDATA = 0x18, RXDATA = 0x1c, SDC_CFG = 0x30,
    CMD = 0x34, ARG = 0x38, STS = 0x3c, RESP0 = 0x40, BLKNUM = 0x50,
    DMA_SA = 0x90, DMA_CA = 0x94, DMA_CTRL = 0x98, DMA_CFG = 0x9c,
    PATCH0 = 0xb0, PATCH1 = 0xb4, PAD0 = 0xe0, PAD1 = 0xe4,
    PAD2 = 0xe8, TUNE = 0xec, RDDLY0 = 0xf0, RDDLY1 = 0xf4,
    VERSION = 0x100, ECO = 0x104,
};
#define CFG_MODE       (1u << 0)
#define CFG_CKPDN      (1u << 1)
#define CFG_RST        (1u << 2)
#define CFG_PIO        (1u << 3)
#define CFG_CKSTB      (1u << 7)
#define CFG_CLK_MASK   0x0003ff00u
#define INT_CMDRDY     (1u << 8)
#define INT_SDIO       (1u << 7)
#define SDC_SDIO_IRQ   (1u << 20)
#define INT_CMDTMO     (1u << 9)
#define INT_CMDCRC     (1u << 10)
#define INT_XFER       (1u << 12)
#define INT_DATTO      (1u << 14)
#define INT_DATCRC     (1u << 15)
#define FIFO_CLR       (1u << 31)
#define R1_RANGE       (1u << 31)
#define R1_BLOCK_LEN   (1u << 29)
#define R1_WP          (1u << 26)
#define R1_ILLEGAL     (1u << 22)
#define R1_ERROR       (1u << 19)
#define R1_SWITCH      (1u << 7)
#define R1_READY       (1u << 8)
#define R1_APP         (1u << 5)
#define FIFO_SIZE      128u
#define MAX_TRANSFER   (1024u * 1024u)
#define EMMC_SECTORS    7634944u
#define STEP_NS        1000
#define BUSY_NS        50000

typedef enum {
    CARD_IDLE, CARD_READY, CARD_IDENT, CARD_STBY, CARD_TRAN,
    CARD_DATA, CARD_RCV, CARD_PRG,
} CardState;

typedef enum {
    FAULT_NONE, FAULT_CMD_TIMEOUT, FAULT_READ_CRC, FAULT_SHORT_READ,
    FAULT_STOP_BUSY, FAULT_CLOCK, FAULT_SD_STOP_RANGE,
} FaultMode;

struct PD10MSDCState {
    SysBusDevice parent_obj;
    MemoryRegion mmio;
    qemu_irq irq;
    BlockBackend *blk;
    bool emmc;
    bool sdio, wifi_loopback;
    char *wifi_fault;
    PD10MT6620 wifi;
    char *fault;
    FaultMode fault_mode;
    bool fault_used;
    uint64_t sectors;
    bool read_only;
    uint32_t regs[0x108 / 4];
    QEMUTimer *command_timer, *data_timer, *busy_timer, *clock_timer;
    QEMUTimer *reset_timer, *fifo_timer;
    bool command_pending, data_busy, card_busy, clock_stable;
    bool reset_pending, fifo_clearing;
    uint32_t command_raw, command_arg;
    CardState state, busy_next_state;
    bool busy_next_data;
    uint16_t rca;
    bool app_cmd;
    unsigned sd_width;
    uint32_t card_error;
    uint8_t cid[16], csd[16], ext_csd[512];
    uint8_t fifo[FIFO_SIZE];
    unsigned fifo_head, fifo_count;
    uint8_t *data;
    unsigned data_len, data_limit, card_pos, guest_pos;
    uint64_t data_offset;
    bool data_active, data_write, data_multi, data_media, late_crc;
    bool sd_read_complete; /* Survives FIFO teardown only until the next CMD. */
};

static void pd10_msdc_raise(PD10MSDCState *s, uint32_t bits)
{
    s->regs[INT / 4] |= bits;
    if (s->sdio && (s->regs[SDC_CFG / 4] & SDC_SDIO_IRQ) &&
        pd10_mt6620_irq_pending(&s->wifi)) {
        s->regs[INT / 4] |= INT_SDIO;
    }
    qemu_set_irq(s->irq, !!(s->regs[INT / 4] & s->regs[INTEN / 4]));
}

static bool pd10_msdc_present(PD10MSDCState *s)
{
    return s->sdio || (s->blk && blk_is_inserted(s->blk));
}

static void pd10_msdc_schedule(QEMUTimer *timer, int64_t delay)
{
    timer_mod(timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + delay);
}

static void pd10_msdc_drop_data(PD10MSDCState *s)
{
    timer_del(s->data_timer);
    g_clear_pointer(&s->data, g_free);
    s->data_active = false;
    s->data_len = s->data_limit = s->card_pos = s->guest_pos = 0;
    s->fifo_head = s->fifo_count = 0;
    s->late_crc = false;
}

static void pd10_msdc_data_error(PD10MSDCState *s, uint32_t interrupt)
{
    bool active = s->data_active;
    bool multi = active && s->data_multi;

    s->sd_read_complete = false;
    pd10_msdc_drop_data(s);
    if (active) {
        s->data_busy = multi || s->card_busy;
        if (!multi && !s->card_busy) {
            s->state = CARD_TRAN;
        }
        s->card_error |= R1_ERROR;
    }
    pd10_msdc_raise(s, interrupt);
}

static uint32_t pd10_msdc_status(PD10MSDCState *s, uint32_t error, bool app)
{
    uint32_t v = ((uint32_t)s->state << 9) | error | s->card_error;

    if (!s->card_busy && s->state != CARD_PRG) {
        v |= R1_READY;
    }
    if (app) {
        v |= R1_APP;
    }
    s->card_error = 0; /* R1 error status is consumed by a response. */
    return v;
}

static void pd10_msdc_reply(PD10MSDCState *s, uint32_t value)
{
    s->regs[RESP0 / 4] = value;
    pd10_msdc_raise(s, INT_CMDRDY);
}

static void pd10_msdc_r1(PD10MSDCState *s, uint32_t error, bool app)
{
    pd10_msdc_reply(s, pd10_msdc_status(s, error, app));
}

static void pd10_msdc_r2(PD10MSDCState *s, const uint8_t *bytes)
{
    unsigned i;

    if (((s->command_raw >> 7) & 7) != 2) {
        pd10_msdc_raise(s, INT_CMDTMO);
        return;
    }
    for (i = 0; i < 4; i++) {
        s->regs[RESP0 / 4 + i] = ldl_be_p(bytes + 12 - i * 4);
    }
    pd10_msdc_raise(s, INT_CMDRDY);
}

static uint8_t pd10_msdc_crc7(const uint8_t *p, unsigned n)
{
    uint8_t crc = 0;
    unsigned i, b;

    for (i = 0; i < n; i++) {
        for (b = 0; b < 8; b++) {
            unsigned feedback = ((crc >> 6) ^ (p[i] >> (7 - b))) & 1;
            crc = ((crc << 1) & 127) ^ (feedback ? 9 : 0);
        }
    }
    return (crc << 1) | 1;
}

static void pd10_msdc_bits(uint8_t *p, unsigned lsb, unsigned n, uint32_t v)
{
    unsigned i;

    for (i = 0; i < n; i++) {
        unsigned bit = lsb + i;
        unsigned byte = 15 - bit / 8;
        p[byte] = (p[byte] & ~(1u << (bit % 8))) |
                  (((v >> i) & 1) << (bit % 8));
    }
}

static void pd10_msdc_profile(PD10MSDCState *s)
{
    memset(s->cid, 0, sizeof(s->cid));
    s->cid[0] = 0xfe; /* Synthetic; not a Samsung/MediaTek identity. */
    s->cid[1] = s->emmc ? 1 : 'Q';
    s->cid[2] = 'T';
    memcpy(s->cid + 3, s->emmc ? "PD10EM" : "PD10S", s->emmc ? 6 : 5);
    s->cid[s->emmc ? 9 : 8] = 0x10;
    stl_be_p(s->cid + (s->emmc ? 10 : 9), 0x50443130);
    s->cid[14] = s->emmc ? 0x1a : 0xa1;
    s->cid[15] = pd10_msdc_crc7(s->cid, 15);
    memset(s->csd, 0, sizeof(s->csd));
    pd10_msdc_bits(s->csd, 126, 2, s->emmc ? 3 : 1);
    if (s->emmc) {
        pd10_msdc_bits(s->csd, 122, 4, 4); /* MMC v4, use EXT_CSD. */
        pd10_msdc_bits(s->csd, 62, 12, 0xfff);
        pd10_msdc_bits(s->csd, 47, 3, 7);
    } else {
        pd10_msdc_bits(s->csd, 48, 22, s->sectors / 1024 - 1);
        pd10_msdc_bits(s->csd, 46, 1, 1);
        pd10_msdc_bits(s->csd, 39, 7, 127);
    }
    pd10_msdc_bits(s->csd, 112, 8, 0x0e); /* Nominal test TAAC. */
    pd10_msdc_bits(s->csd, 96, 8, 0x32);  /* Legacy 25 MHz. */
    /* Basic, block read/write, and SD application commands; no erase/WP. */
    pd10_msdc_bits(s->csd, 84, 12, s->emmc ? 0x15 : 0x115);
    pd10_msdc_bits(s->csd, 80, 4, 9);
    pd10_msdc_bits(s->csd, 26, 3, 2);
    pd10_msdc_bits(s->csd, 22, 4, 9);
    s->csd[15] = pd10_msdc_crc7(s->csd, 15);
    memset(s->ext_csd, 0, sizeof(s->ext_csd));
    s->ext_csd[192] = 5; /* Observed PD10 eMMC revision, v4.41. */
    s->ext_csd[194] = 2;
    s->ext_csd[196] = 0; /* No high speed/DDR mode in this prototype. */
    s->ext_csd[226] = 8; /* Boot0 and Boot1: 1 MiB each, not addressable. */
    s->ext_csd[168] = 1; /* RPMB: 128 KiB, not addressable. */
    s->ext_csd[224] = 1;
    s->ext_csd[223] = 1;
    s->ext_csd[221] = 1;
    s->ext_csd[504] = 1;
    stl_le_p(s->ext_csd + 212, EMMC_SECTORS);
}

static void pd10_msdc_card_reset(PD10MSDCState *s)
{
    pd10_msdc_drop_data(s);
    timer_del(s->busy_timer);
    s->state = CARD_IDLE;
    s->card_busy = s->data_busy = false;
    s->app_cmd = false;
    s->rca = 0;
    s->sd_width = 1;
    s->card_error = 0;
    if (s->sdio) {
        pd10_mt6620_reset(&s->wifi);
        pd10_mt6620_set_fault(&s->wifi, s->wifi_fault ? s->wifi_fault : "none");
        pd10_mt6620_set_lab_loopback(&s->wifi, s->wifi_loopback);
    } else {
        pd10_msdc_profile(s);
    }
}

static void pd10_msdc_busy_done(void *opaque)
{
    PD10MSDCState *s = opaque;

    s->card_busy = false;
    s->state = s->busy_next_state;
    s->data_busy = s->busy_next_data;
}

static void pd10_msdc_busy(PD10MSDCState *s, CardState next, bool multi,
                           bool stuck)
{
    timer_del(s->busy_timer);
    s->card_busy = s->data_busy = true;
    s->state = CARD_PRG;
    s->busy_next_state = next;
    s->busy_next_data = multi;
    if (!stuck) {
        pd10_msdc_schedule(s->busy_timer, BUSY_NS);
    }
}

static void pd10_msdc_data_step(void *opaque)
{
    PD10MSDCState *s = opaque;
    unsigned n;
    int ret;

    if (!s->data_active || !(s->regs[CFG / 4] & CFG_PIO)) {
        return;
    }
    if (!s->data_write) {
        if (s->fifo_count || s->card_pos >= s->data_limit) {
            return;
        }
        n = MIN(FIFO_SIZE, s->data_limit - s->card_pos);
        memcpy(s->fifo, s->data + s->card_pos, n);
        s->fifo_head = 0;
        s->fifo_count = n;
        s->card_pos += n;
        if (s->card_pos == s->data_limit) {
            /* Wire-side completion can precede the last FIFO drain. */
            pd10_msdc_raise(s, INT_XFER);
            if (!s->data_multi) {
                s->data_busy = false;
                s->state = CARD_TRAN;
            }
        }
        return;
    }
    n = s->fifo_count;
    if (n) {
        memcpy(s->data + s->card_pos, s->fifo, n);
        s->card_pos += n;
        s->fifo_count = s->fifo_head = 0;
    }
    if (s->card_pos != s->data_len) {
        return;
    }
    /* A fixed SDIO FIFO packet commits once, only after every PIO byte.
     * Unlike SD memory, CMD53 completes without CMD12 or DAT0 busy. */
    if (s->sdio) {
        uint32_t arg = s->command_arg;
        uint32_t r5 = pd10_mt6620_cmd53(&s->wifi, true, (arg >> 28) & 7,
                                       (arg >> 9) & 0x1ffff,
                                       !!(arg & (1u << 26)), s->data,
                                       s->data_len);
        pd10_msdc_drop_data(s);
        s->state = CARD_TRAN;
        s->data_busy = false;
        pd10_msdc_raise(s, r5 ? INT_DATTO : INT_XFER);
        return;
    }
    /* No acknowledgement of a write before the backend accepts it. */
    ret = blk_pwrite(s->blk, s->data_offset, s->data_len, s->data, 0);
    if (ret >= 0) {
        ret = blk_flush(s->blk); /* EXT_CSD cache is disabled. */
    }
    if (ret < 0) {
        qemu_log_mask(LOG_GUEST_ERROR, "pd10-msdc: backend write failed %d\n",
                      ret);
        pd10_msdc_data_error(s, INT_DATTO);
        return;
    }
    pd10_msdc_busy(s, s->data_multi ? CARD_RCV : CARD_TRAN,
                   s->data_multi, false);
    pd10_msdc_drop_data(s);
    pd10_msdc_raise(s, INT_XFER);
}

static bool pd10_msdc_dimensions(PD10MSDCState *s, unsigned bytes,
                                 bool write, bool multi)
{
    uint32_t raw = s->command_raw;
    unsigned dtype = (raw >> 11) & 3;
    unsigned block = (raw >> 16) & 4095;
    uint64_t blocks = multi ? s->regs[BLKNUM / 4] : 1;

    return dtype == (multi ? 2 : 1) && !!(raw & (1u << 13)) == write &&
           !(raw & (3u << 28)) && block && block <= 512 && blocks &&
           blocks * block == bytes;
}

static void pd10_msdc_begin_data(PD10MSDCState *s, const uint8_t *payload,
                                 unsigned bytes, uint64_t offset, bool write,
                                 bool multi, bool media, bool app)
{
    unsigned width = (s->regs[SDC_CFG / 4] >> 16) & 3;
    unsigned card_width = s->emmc ? s->ext_csd[183] : (s->sd_width == 4);
    int ret;

    if (bytes == 0 || bytes > MAX_TRANSFER ||
        !pd10_msdc_dimensions(s, bytes, write, multi)) {
        pd10_msdc_r1(s, R1_BLOCK_LEN, app);
        return;
    }
    if (s->state != CARD_TRAN || s->card_busy) {
        pd10_msdc_r1(s, R1_ILLEGAL, app);
        return;
    }
    if (write && s->read_only) {
        pd10_msdc_r1(s, R1_WP, app);
        return;
    }
    pd10_msdc_drop_data(s);
    s->data = g_malloc0(bytes);
    s->data_len = s->data_limit = bytes;
    s->data_offset = offset;
    s->data_write = write;
    s->data_multi = multi;
    s->data_media = media;
    s->data_active = s->data_busy = true;
    /* R1 describes the state when the command is accepted. */
    pd10_msdc_r1(s, 0, app);
    s->state = write ? CARD_RCV : CARD_DATA;
    if (width != card_width) {
        pd10_msdc_data_error(s, INT_DATCRC);
        return;
    }
    if (!write) {
        if (media) {
            ret = blk_pread(s->blk, offset, bytes, s->data, 0);
            if (ret < 0) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "pd10-msdc: backend read failed %d\n", ret);
                pd10_msdc_data_error(s, INT_DATTO);
                return;
            }
        } else {
            memcpy(s->data, payload, bytes);
        }
        if (media && !s->fault_used && s->fault_mode == FAULT_SHORT_READ) {
            s->data_limit = bytes / 2;
            s->fault_used = true;
        } else if (media && !s->fault_used &&
                   s->fault_mode == FAULT_READ_CRC) {
            s->late_crc = s->fault_used = true;
        }
        if (s->regs[CFG / 4] & CFG_PIO) {
            pd10_msdc_schedule(s->data_timer, STEP_NS);
        }
    }
}

static void pd10_msdc_app_command(PD10MSDCState *s, unsigned cmd, uint32_t arg)
{
    uint8_t data[64] = { 0 };

    switch (cmd) {
    case 41: /* SD_SEND_OP_COND, sector addressing only. */
        if (s->state != CARD_IDLE && s->state != CARD_READY) {
            pd10_msdc_r1(s, R1_ILLEGAL, true);
        } else {
            s->state = CARD_READY;
            pd10_msdc_reply(s, 0xc0ff8000u);
        }
        break;
    case 6: /* SET_BUS_WIDTH */
        if (s->state != CARD_TRAN || (arg != 0 && arg != 2)) {
            pd10_msdc_r1(s, R1_ILLEGAL, true);
        } else {
            s->sd_width = arg == 2 ? 4 : 1;
            pd10_msdc_r1(s, 0, true);
        }
        break;
    case 51: /* SCR: SD 2.0, 1/4 bit, no CMD23 capability. */
        data[0] = 2;
        data[1] = 5;
        pd10_msdc_begin_data(s, data, 8, 0, false, false, false, true);
        break;
    case 13: /* SD_STATUS; no speed-class or allocation-unit claims. */
        data[0] = s->sd_width == 4 ? 0x80 : 0;
        pd10_msdc_begin_data(s, data, 64, 0, false, false, false, true);
        break;
    default:
        pd10_msdc_r1(s, R1_ILLEGAL, true);
        break;
    }
}

static void pd10_msdc_switch(PD10MSDCState *s, uint32_t arg)
{
    unsigned access = arg >> 24, index = (arg >> 16) & 255;
    unsigned value = (arg >> 8) & 255;
    bool allowed;

    allowed = access == 3 && (arg & 255) == 1 &&
              ((index == 183 && value <= 2) ||
               (index == 185 && value == 0) ||
               (index == 175 && value <= 1) ||
               (index == 179 && value == 0));
    if (s->state != CARD_TRAN || !allowed) {
        pd10_msdc_r1(s, R1_SWITCH, false);
        return;
    }
    s->ext_csd[index] = value;
    pd10_msdc_busy(s, CARD_TRAN, false, false);
    pd10_msdc_r1(s, 0, false);
}

static void pd10_msdc_sdio_data(PD10MSDCState *s, uint32_t arg)
{
    bool write = !!(arg & (1u << 31));
    bool block_mode = !!(arg & (1u << 27));
    bool increment = !!(arg & (1u << 26));
    unsigned fn = (arg >> 28) & 7, addr = (arg >> 9) & 0x1ffff;
    unsigned count = arg & 511, block, blocks, bytes;
    unsigned width = (s->regs[SDC_CFG / 4] >> 16) & 3;
    unsigned card_width = pd10_mt6620_bus_width(&s->wifi) == 4 ? 1 : 0;
    uint32_t r5;

    if (s->state != CARD_TRAN || s->data_active || s->card_busy) {
        pd10_msdc_reply(s, PD10_MT6620_R5_ERROR);
        return;
    }
    if (fn != 1) {
        pd10_msdc_reply(s, PD10_MT6620_R5_FUNCTION);
        return;
    }
    if (block_mode) {
        /* Count=0 denotes an open-ended SDIO transfer; not implemented. */
        block = pd10_mt6620_block_size(&s->wifi, fn);
        blocks = count;
    } else {
        block = count ? count : 512;
        blocks = 1;
    }
    bytes = block * blocks;
    if (!block || block > 512 || !blocks || bytes > MAX_TRANSFER ||
        ((s->command_raw >> 16) & 4095) != block ||
        s->regs[BLKNUM / 4] != blocks ||
        !pd10_msdc_dimensions(s, bytes, write, blocks > 1)) {
        pd10_msdc_reply(s, PD10_MT6620_R5_RANGE);
        return;
    }
    r5 = pd10_mt6620_validate(&s->wifi, write, fn, addr, increment, bytes);
    if (r5) {
        pd10_msdc_reply(s, r5);
        return;
    }
    if (width != card_width) {
        pd10_msdc_reply(s, 0);
        pd10_msdc_raise(s, INT_DATCRC);
        return;
    }
    pd10_msdc_drop_data(s);
    s->data = g_malloc0(bytes);
    s->data_len = s->data_limit = bytes;
    s->data_active = s->data_busy = true;
    s->data_write = write;
    /* CMD53 block mode has a finite count and does not require CMD12. */
    s->data_multi = false;
    s->data_media = false;
    if (!write) {
        r5 = pd10_mt6620_cmd53(&s->wifi, false, fn, addr, increment,
                              s->data, bytes);
        if (r5) {
            pd10_msdc_drop_data(s);
            s->data_busy = false;
            pd10_msdc_reply(s, r5);
            return;
        }
    }
    /* SDIO function state is independent of the SD-memory DATA/RCV states.
     * An interrupted CMD53 can be retried after a controller FIFO reset. */
    s->state = CARD_TRAN;
    pd10_msdc_reply(s, 0);
    if (!write && (s->regs[CFG / 4] & CFG_PIO)) {
        pd10_msdc_schedule(s->data_timer, STEP_NS);
    }
}

static void pd10_msdc_sdio_command(PD10MSDCState *s, unsigned cmd,
                                   uint32_t arg)
{
    switch (cmd) {
    case 5: /* IO_SEND_OP_COND: one function, no memory, 3.3 V only. */
        if (s->state != CARD_IDLE && s->state != CARD_READY) {
            pd10_msdc_raise(s, INT_CMDTMO);
            return;
        }
        if (arg && !(arg & 0x00ff8000u)) {
            pd10_msdc_reply(s, 0x10000000u | 0x00ff8000u);
        } else {
            if (arg) {
                s->state = CARD_READY;
            }
            pd10_msdc_reply(s, 0x90000000u | 0x00ff8000u);
        }
        break;
    case 3:
        if (s->state != CARD_READY || arg) {
            pd10_msdc_raise(s, INT_CMDTMO);
        } else {
            s->rca = 1;
            s->state = CARD_STBY;
            pd10_msdc_reply(s, (uint32_t)s->rca << 16);
        }
        break;
    case 7:
        if (arg == 0 && s->state == CARD_TRAN) {
            s->state = CARD_STBY;
            pd10_msdc_reply(s, 0);
        } else if (arg >> 16 != s->rca || s->state != CARD_STBY) {
            pd10_msdc_raise(s, INT_CMDTMO);
        } else {
            s->state = CARD_TRAN;
            pd10_msdc_reply(s, 0);
        }
        break;
    case 52:
        {
            uint32_t r5 = pd10_mt6620_cmd52(&s->wifi, arg);
            bool abort = (arg & (1u << 31)) && !((arg >> 28) & 7) &&
                         ((arg >> 9) & 0x1ffff) == 6;
            if (!(r5 & 0xcb00u) && abort &&
                ((arg & 8) || (arg & 255) == 1)) {
                pd10_msdc_drop_data(s);
                s->data_busy = false;
                s->state = (arg & 8) ? CARD_IDLE : CARD_TRAN;
                if (arg & 8) {
                    s->rca = 0;
                }
            }
            pd10_msdc_reply(s, r5);
        }
        break;
    case 53:
        pd10_msdc_sdio_data(s, arg);
        break;
    default:
        /* SD memory commands must not accidentally enumerate this IO card. */
        pd10_msdc_raise(s, INT_CMDTMO);
        break;
    }
}

static void pd10_msdc_command_done(void *opaque)
{
    PD10MSDCState *s = opaque;
    uint32_t arg = s->command_arg, response;
    unsigned cmd = s->command_raw & 63, group;
    bool app = s->app_cmd;
    bool multi, write, stop_range;
    uint64_t blocks, bytes;
    uint8_t data[64] = { 0 };

    s->command_pending = false;
    s->app_cmd = false;
    if (cmd != 12) {
        s->sd_read_complete = false;
    }
    if (cmd == 0) {
        pd10_msdc_card_reset(s);
        pd10_msdc_raise(s, INT_CMDRDY);
        return;
    }
    if (!pd10_msdc_present(s)) {
        pd10_msdc_raise(s, INT_CMDTMO);
        return;
    }
    if (s->sdio) {
        pd10_msdc_sdio_command(s, cmd, arg);
        return;
    }
    if (app && !s->emmc) {
        pd10_msdc_app_command(s, cmd, arg);
        return;
    }
    if ((cmd == 17 || cmd == 18) && !s->fault_used &&
        s->fault_mode == FAULT_CMD_TIMEOUT) {
        s->fault_used = true;
        pd10_msdc_raise(s, INT_CMDTMO);
        return;
    }
    switch (cmd) {
    case 1:
        if (!s->emmc) {
            pd10_msdc_raise(s, INT_CMDTMO);
        } else if (s->state == CARD_IDLE || s->state == CARD_READY) {
            s->state = CARD_READY;
            pd10_msdc_reply(s, 0xc0ff8000u);
        } else {
            pd10_msdc_r1(s, R1_ILLEGAL, false);
        }
        break;
    case 2:
        if (s->state != CARD_READY) {
            pd10_msdc_r1(s, R1_ILLEGAL, false);
        } else {
            s->state = CARD_IDENT;
            pd10_msdc_r2(s, s->cid);
        }
        break;
    case 3:
        if (s->state != CARD_IDENT && s->state != CARD_STBY) {
            pd10_msdc_r1(s, R1_ILLEGAL, false);
            break;
        }
        s->rca = s->emmc ? arg >> 16 : 1;
        if (!s->rca) {
            pd10_msdc_r1(s, R1_RANGE, false);
            break;
        }
        s->state = CARD_STBY;
        pd10_msdc_reply(s, s->emmc ? pd10_msdc_status(s, 0, false) :
                           ((uint32_t)s->rca << 16) | (CARD_STBY << 9) |
                           R1_READY);
        break;
    case 5: /* No SDIO or MMC sleep/awake implementation. */
        pd10_msdc_raise(s, INT_CMDTMO);
        break;
    case 6:
        if (s->emmc) {
            pd10_msdc_switch(s, arg);
        } else {
            /* SD switch-function query, default SDR only. */
            if (arg & (1u << 31)) {
                for (group = 0; group < 6; group++) {
                    unsigned function = (arg >> (4 * group)) & 15;
                    if (function != 0 && function != 15) {
                        pd10_msdc_r1(s, R1_ILLEGAL, false);
                        return;
                    }
                }
            }
            data[13] = 1; /* group 1 supports only default function 0 */
            pd10_msdc_begin_data(s, data, 64, 0, false, false, false, false);
        }
        break;
    case 7:
        if (arg == 0) {
            if (s->state != CARD_STBY && s->state != CARD_TRAN) {
                pd10_msdc_r1(s, R1_ILLEGAL, false);
                break;
            }
            s->state = CARD_STBY;
            pd10_msdc_raise(s, INT_CMDRDY);
        } else if (arg >> 16 != s->rca || s->state != CARD_STBY) {
            pd10_msdc_raise(s, INT_CMDTMO);
        } else {
            pd10_msdc_busy(s, CARD_TRAN, false, false);
            pd10_msdc_r1(s, 0, false);
        }
        break;
    case 8:
        if (s->emmc) {
            pd10_msdc_begin_data(s, s->ext_csd, 512, 0,
                                 false, false, false, false);
        } else if (s->state == CARD_IDLE && (arg & 0xf00) == 0x100) {
            pd10_msdc_reply(s, arg & 0xfff);
        } else {
            pd10_msdc_raise(s, INT_CMDTMO);
        }
        break;
    case 9:
    case 10:
        if ((s->state != CARD_STBY && s->state != CARD_TRAN) ||
            arg >> 16 != s->rca) {
            pd10_msdc_raise(s, INT_CMDTMO);
        } else {
            pd10_msdc_r2(s, cmd == 9 ? s->csd : s->cid);
        }
        break;
    case 12:
        if (!(s->command_raw & (1u << 14)) || arg ||
            (s->state != CARD_DATA && s->state != CARD_RCV &&
             s->state != CARD_PRG)) {
            pd10_msdc_r1(s, R1_ILLEGAL, false);
            break;
        }
        multi = s->data_multi;
        /* The host count is finite; this profile reproduces a recorded
         * post-data STOP status from an open-ended SD read. It does not
         * simulate card progression beyond that count or make an invalid
         * CMD18 extent legal, and requires every valid data byte. */
        stop_range = !s->emmc && s->sd_read_complete && !s->fault_used &&
                     s->fault_mode == FAULT_SD_STOP_RANGE;
        response = pd10_msdc_status(s, stop_range ? R1_RANGE : 0, false);
        if (stop_range) {
            s->fault_used = true;
        }
        s->sd_read_complete = false;
        pd10_msdc_drop_data(s);
        write = multi && !s->fault_used && s->fault_mode == FAULT_STOP_BUSY;
        if (write) {
            s->fault_used = true;
        }
        pd10_msdc_busy(s, CARD_TRAN, false, write);
        /* Preserve the pre-STOP DATA/RCV state in R1 during busy release. */
        pd10_msdc_reply(s, response);
        break;
    case 13:
        if (arg >> 16 != s->rca || s->state < CARD_STBY) {
            pd10_msdc_raise(s, INT_CMDTMO);
        } else {
            pd10_msdc_r1(s, 0, false);
        }
        break;
    case 16:
        pd10_msdc_r1(s, s->state != CARD_TRAN ? R1_ILLEGAL :
                         arg != 512 ? R1_BLOCK_LEN : 0, false);
        break;
    case 17:
    case 18:
    case 24:
    case 25:
        multi = cmd == 18 || cmd == 25;
        write = cmd == 24 || cmd == 25;
        blocks = multi ? s->regs[BLKNUM / 4] : 1;
        bytes = blocks * 512;
        if (!blocks || bytes > MAX_TRANSFER ||
            arg >= s->sectors || blocks > s->sectors - arg) {
            pd10_msdc_r1(s, R1_RANGE, false);
            break;
        }
        pd10_msdc_begin_data(s, NULL, bytes, (uint64_t)arg * 512,
                             write, multi, true, false);
        break;
    case 55:
        if (s->emmc || (s->state >= CARD_STBY && arg >> 16 != s->rca)) {
            pd10_msdc_raise(s, INT_CMDTMO);
        } else {
            s->app_cmd = true;
            pd10_msdc_r1(s, 0, true);
        }
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "pd10-msdc: unsupported CMD%u\n", cmd);
        pd10_msdc_r1(s, R1_ILLEGAL, false);
        break;
    }
}

static void pd10_msdc_clock_done(void *opaque)
{
    PD10MSDCState *s = opaque;
    s->clock_stable = s->fault_mode != FAULT_CLOCK &&
                      (s->regs[CFG / 4] & CFG_MODE);
}

static void pd10_msdc_reset_done(void *opaque)
{
    PD10MSDCState *s = opaque;
    s->reset_pending = false;
}

static void pd10_msdc_fifo_done(void *opaque)
{
    PD10MSDCState *s = opaque;
    s->fifo_clearing = false;
}

static void pd10_msdc_controller_reset(PD10MSDCState *s)
{
    timer_del(s->command_timer);
    timer_del(s->fifo_timer);
    s->command_pending = s->fifo_clearing = false;
    s->sd_read_complete = false;
    pd10_msdc_drop_data(s);
    s->data_busy = s->card_busy;
    s->regs[INT / 4] = s->regs[INTEN / 4] = 0;
    qemu_set_irq(s->irq, 0);
    /* Deliberately preserve the card state and card programming timer. */
}

static bool pd10_msdc_register(hwaddr off)
{
    switch (off) {
    case CFG: case IOCON: case PS: case INT: case INTEN: case FIFOCS:
    case TXDATA: case RXDATA: case SDC_CFG: case CMD: case ARG: case STS:
    case RESP0: case RESP0 + 4: case RESP0 + 8: case RESP0 + 12:
    case BLKNUM: case DMA_SA: case DMA_CA: case DMA_CTRL: case DMA_CFG:
    case PATCH0: case PATCH1: case PAD0: case PAD1: case PAD2: case TUNE:
    case RDDLY0: case RDDLY1: case VERSION: case ECO:
        return true;
    default:
        return false;
    }
}

static uint64_t pd10_msdc_read(void *opaque, hwaddr offset, unsigned size)
{
    PD10MSDCState *s = opaque;
    hwaddr off = offset & ~3;
    unsigned shift = (offset & 3) * 8, i;
    uint32_t v;

    if (!pd10_msdc_register(off) || (offset & 3) + size > 4) {
        qemu_log_mask(LOG_UNIMP, "pd10-msdc: read offset 0x%" HWADDR_PRIx "\n",
                      offset);
        return 0;
    }
    switch (off) {
    case CFG:
        v = (s->regs[CFG / 4] & ~(CFG_CKSTB | CFG_RST)) |
            (s->clock_stable ? CFG_CKSTB : 0) |
            (s->reset_pending ? CFG_RST : 0);
        break;
    case PS:
        v = (s->regs[PS / 4] & 0x0000f001) | (0xffu << 16) | (1u << 24);
        if (!pd10_msdc_present(s)) {
            v |= 2; /* active-low card detect */
        }
        if (s->card_busy) {
            v &= ~(1u << 16);
        }
        break;
    case STS:
        v = (s->data_busy ? 1 : 0) | (s->command_pending ? 2 : 0);
        break;
    case FIFOCS:
        v = (s->fifo_clearing ? FIFO_CLR : 0) |
            (s->data_write ? s->fifo_count << 16 : s->fifo_count);
        break;
    case RXDATA:
        if (offset != RXDATA || !s->data_active || s->data_write ||
            !(s->regs[CFG / 4] & CFG_PIO) || size > s->fifo_count) {
            qemu_log_mask(LOG_GUEST_ERROR, "pd10-msdc: RX FIFO underflow\n");
            pd10_msdc_data_error(s, INT_DATTO);
            return 0;
        }
        v = 0;
        for (i = 0; i < size; i++) {
            v |= (uint32_t)s->fifo[s->fifo_head++] << (8 * i);
        }
        s->fifo_count -= size;
        s->guest_pos += size;
        if (!s->fifo_count) {
            if (s->guest_pos == s->data_limit) {
                bool late_crc = s->late_crc;
                bool complete = !s->sdio && !s->emmc && s->data_media &&
                                s->data_multi && !s->data_write &&
                                s->guest_pos == s->data_len && !late_crc;
                pd10_msdc_drop_data(s);
                s->sd_read_complete = complete;
                if (late_crc) {
                    pd10_msdc_raise(s, INT_DATCRC);
                }
            } else {
                pd10_msdc_schedule(s->data_timer, STEP_NS);
            }
        }
        return v;
    case TXDATA:
        qemu_log_mask(LOG_GUEST_ERROR, "pd10-msdc: read from TX FIFO\n");
        return 0;
    case DMA_CFG:
        v = s->regs[off / 4] & ~1u; /* Unsupported engine is never ACTIVE. */
        break;
    case DMA_CTRL:
        v = s->regs[off / 4] & ~3u;
        break;
    case VERSION:
        v = 0; /* Unknown silicon ID, not a fabricated captured value. */
        break;
    case ECO:
        v = 4; /* Explicit test profile selects old driver's ECO>=4 path. */
        break;
    default:
        v = s->regs[off / 4];
        break;
    }
    return (v >> shift) & (size == 4 ? UINT32_MAX : (1u << (size * 8)) - 1);
}

static void pd10_msdc_write(void *opaque, hwaddr offset, uint64_t value,
                            unsigned size)
{
    PD10MSDCState *s = opaque;
    hwaddr off = offset & ~3;
    unsigned shift = (offset & 3) * 8, i, cmd;
    uint32_t mask = size == 4 ? UINT32_MAX : ((1u << (size * 8)) - 1) << shift;
    uint32_t bits = ((uint32_t)value << shift) & mask;
    uint32_t old, v;

    if (!pd10_msdc_register(off) || (offset & 3) + size > 4) {
        qemu_log_mask(LOG_UNIMP, "pd10-msdc: write offset 0x%" HWADDR_PRIx "\n",
                      offset);
        return;
    }
    old = s->regs[off / 4];
    v = (old & ~mask) | bits;
    switch (off) {
    case CFG:
        s->regs[off / 4] = v & ~(CFG_CKSTB | CFG_RST);
        if (((old ^ v) & (CFG_CLK_MASK | CFG_MODE)) || !s->clock_stable) {
            s->clock_stable = false;
            pd10_msdc_schedule(s->clock_timer, STEP_NS);
        }
        if (bits & CFG_RST) {
            pd10_msdc_controller_reset(s);
            s->reset_pending = true;
            pd10_msdc_schedule(s->reset_timer, STEP_NS);
        }
        break;
    case INT:
        s->regs[off / 4] &= ~bits;
        pd10_msdc_raise(s, 0);
        break;
    case INTEN:
        s->regs[off / 4] = v;
        pd10_msdc_raise(s, 0);
        break;
    case SDC_CFG:
        s->regs[off / 4] = v;
        pd10_msdc_raise(s, 0);
        break;
    case PS:
        s->regs[off / 4] = v & 0x0000f001;
        break;
    case FIFOCS:
        if (bits & FIFO_CLR) {
            if (s->data_active) {
                pd10_msdc_data_error(s, INT_DATTO);
            }
            s->fifo_head = s->fifo_count = 0;
            s->fifo_clearing = true;
            pd10_msdc_schedule(s->fifo_timer, STEP_NS);
        }
        break;
    case TXDATA:
        if (offset != TXDATA || !s->data_active || !s->data_write ||
            !(s->regs[CFG / 4] & CFG_PIO) ||
            size > FIFO_SIZE - s->fifo_count ||
            size > s->data_len - s->guest_pos) {
            qemu_log_mask(LOG_GUEST_ERROR, "pd10-msdc: invalid TX FIFO write\n");
            pd10_msdc_data_error(s, INT_DATTO);
            return;
        }
        for (i = 0; i < size; i++) {
            s->fifo[s->fifo_count++] = value >> (8 * i);
        }
        s->guest_pos += size;
        if (!timer_pending(s->data_timer)) {
            pd10_msdc_schedule(s->data_timer, STEP_NS);
        }
        break;
    case CMD:
        if (offset != CMD || size != 4) {
            pd10_msdc_raise(s, INT_CMDCRC);
            break;
        }
        cmd = v & 63;
        if (s->command_pending || s->reset_pending || s->fifo_clearing ||
            !s->clock_stable || !(s->regs[CFG / 4] & CFG_MODE) ||
            !(s->regs[CFG / 4] & CFG_CKPDN) ||
            (s->data_busy && cmd != 0 && cmd != 12 && cmd != 13 &&
             !(s->sdio && cmd == 52 && (s->regs[ARG / 4] & (1u << 31)) &&
               !((s->regs[ARG / 4] >> 28) & 7) &&
               ((s->regs[ARG / 4] >> 9) & 0x1ffff) == 6))) {
            pd10_msdc_raise(s, INT_CMDTMO);
            break;
        }
        s->regs[CMD / 4] = s->command_raw = v;
        s->command_arg = s->regs[ARG / 4];
        memset(&s->regs[RESP0 / 4], 0, 4 * sizeof(uint32_t));
        s->command_pending = true;
        pd10_msdc_schedule(s->command_timer, STEP_NS);
        break;
    case DMA_CTRL:
        s->regs[off / 4] = v & ~3u;
        if (bits & 1) {
            qemu_log_mask(LOG_UNIMP,
                          "pd10-msdc: DMA unsupported; transfer rejected\n");
            pd10_msdc_data_error(s, INT_DATTO);
        }
        break;
    case DMA_CFG:
        s->regs[off / 4] = v & ~1u;
        break;
    case STS: case RXDATA: case RESP0: case RESP0 + 4: case RESP0 + 8:
    case RESP0 + 12: case VERSION: case ECO: case DMA_CA:
        qemu_log_mask(LOG_GUEST_ERROR,
                      "pd10-msdc: write to read-only register 0x%" HWADDR_PRIx
                      "\n", off);
        break;
    default:
        s->regs[off / 4] = v;
        break;
    }
}

static const MemoryRegionOps pd10_msdc_ops = {
    .read = pd10_msdc_read,
    .write = pd10_msdc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 1,
    .valid.max_access_size = 4,
    .impl.min_access_size = 1,
    .impl.max_access_size = 4,
};

static void pd10_msdc_reset(DeviceState *dev)
{
    PD10MSDCState *s = PD10_MSDC(dev);

    pd10_msdc_controller_reset(s);
    timer_del(s->clock_timer);
    timer_del(s->reset_timer);
    memset(s->regs, 0, sizeof(s->regs));
    s->clock_stable = s->reset_pending = false;
    s->fault_used = false;
    pd10_msdc_card_reset(s);
}

static void pd10_msdc_realize(DeviceState *dev, Error **errp)
{
    PD10MSDCState *s = PD10_MSDC(dev);
    static const char *const faults[] = {
        "none", "cmd-timeout", "read-crc", "short-read",
        "cmd12-busy", "clock-timeout", "sd-stop-range",
    };
    int64_t length;
    unsigned i;
    uint64_t perm;

    for (i = 0; i < ARRAY_SIZE(faults); i++) {
        if (!strcmp(s->fault ? s->fault : "none", faults[i])) {
            break;
        }
    }
    if (i == ARRAY_SIZE(faults)) {
        error_setg(errp, "pd10-msdc: unknown fault '%s'", s->fault);
        return;
    }
    s->fault_mode = i;
    if (s->sdio) {
        if (s->emmc || s->blk) {
            error_setg(errp, "pd10-msdc: SDIO function cannot have a storage drive");
            return;
        }
        if (!pd10_mt6620_set_fault(&s->wifi,
                                   s->wifi_fault ? s->wifi_fault : "none")) {
            error_setg(errp, "pd10-msdc: unknown Wi-Fi fault '%s'", s->wifi_fault);
            return;
        }
    }
    s->sectors = s->emmc ? EMMC_SECTORS : 1024;
    if (s->blk) {
        length = blk_getlength(s->blk);
        if (length <= 0 || (s->emmc &&
            length != (int64_t)EMMC_SECTORS * 512) ||
            (!s->emmc && (length % (512 * 1024) ||
                         length > (INT64_C(1) << 41)))) {
            error_setg(errp, "pd10-msdc: invalid USER-only image size: "
                       "eMMC requires 7634944 sectors; SDHC requires a "
                       "nonzero multiple of 512 KiB up to 2 TiB");
            return;
        }
        s->sectors = length / 512;
        s->read_only = !blk_supports_write_perm(s->blk);
        perm = BLK_PERM_CONSISTENT_READ | (s->read_only ? 0 : BLK_PERM_WRITE);
        if (blk_set_perm(s->blk, perm, BLK_PERM_ALL, errp) < 0) {
            return;
        }
    }
    pd10_msdc_reset(dev);
}

static void pd10_msdc_init(Object *obj)
{
    PD10MSDCState *s = PD10_MSDC(obj);

    memory_region_init_io(&s->mmio, obj, &pd10_msdc_ops, s,
                          "pd10-msdc", 0x1000);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
    s->command_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, pd10_msdc_command_done, s);
    s->data_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, pd10_msdc_data_step, s);
    s->busy_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, pd10_msdc_busy_done, s);
    s->clock_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, pd10_msdc_clock_done, s);
    s->reset_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, pd10_msdc_reset_done, s);
    s->fifo_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, pd10_msdc_fifo_done, s);
}

static void pd10_msdc_finalize(Object *obj)
{
    PD10MSDCState *s = PD10_MSDC(obj);

    timer_free(s->command_timer);
    timer_free(s->data_timer);
    timer_free(s->busy_timer);
    timer_free(s->clock_timer);
    timer_free(s->reset_timer);
    timer_free(s->fifo_timer);
    g_free(s->data);
}

static const Property pd10_msdc_properties[] = {
    DEFINE_PROP_BOOL("emmc", PD10MSDCState, emmc, false),
    DEFINE_PROP_BOOL("sdio", PD10MSDCState, sdio, false),
    DEFINE_PROP_BOOL("wifi-loopback", PD10MSDCState, wifi_loopback, false),
    DEFINE_PROP_STRING("wifi-fault", PD10MSDCState, wifi_fault),
    DEFINE_PROP_DRIVE("drive", PD10MSDCState, blk),
    DEFINE_PROP_STRING("fault", PD10MSDCState, fault),
};

static const VMStateDescription pd10_msdc_vmstate = {
    .name = TYPE_PD10_MSDC,
    .unmigratable = true,
};

static void pd10_msdc_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);

    dc->desc = "PD10 MSDC PIO memory-card or MT6620 SDIO/HIF contract model";
    dc->realize = pd10_msdc_realize;
    dc->vmsd = &pd10_msdc_vmstate;
    dc->user_creatable = false;
    device_class_set_legacy_reset(dc, pd10_msdc_reset);
    device_class_set_props(dc, pd10_msdc_properties);
}

static const TypeInfo pd10_msdc_type = {
    .name = TYPE_PD10_MSDC,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(PD10MSDCState),
    .instance_init = pd10_msdc_init,
    .instance_finalize = pd10_msdc_finalize,
    .class_init = pd10_msdc_class_init,
};

static void pd10_msdc_register_types(void)
{
    type_register_static(&pd10_msdc_type);
}
type_init(pd10_msdc_register_types)
