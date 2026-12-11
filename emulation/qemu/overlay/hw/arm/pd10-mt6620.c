/* SPDX-License-Identifier: GPL-2.0-only */
/* MT6620 SDIO/HIF protocol laboratory. See MT6620-MODEL.md for provenance,
 * supported transactions and deliberately absent firmware/RF behavior. */
#include "pd10-mt6620.h"
#include <string.h>

#define WCIR 0x00U
#define WHLPCR 0x04U
#define WSDIOCSR 0x08U
#define WHCR 0x0cU
#define WHISR 0x10U
#define WHIER 0x14U
#define WASR 0x18U
#define WTSR0 0x20U
#define WTSR1 0x24U
#define WTDR0 0x28U
#define WTDR1 0x2cU
#define WRDR0 0x30U
#define WRDR1 0x34U
#define WRPLR 0x48U
#define TX_DONE 1U
#define RX_DONE(p) (2U << (p))
#define FW_OWN_BACK 0x10U
#define FW_CHUNK 2048U
#define R5_ERROR PD10_MT6620_R5_ERROR
#define R5_RANGE PD10_MT6620_R5_RANGE
#define R5_ILLEGAL PD10_MT6620_R5_ILLEGAL

/* Synthetic, standards-compliant CIS: identity matches the target function;
 * CIS placement/strings/capability profile are not a physical card dump. */
static const uint8_t common_cis[] = {
    0x20, 4, 0x7a, 0x03, 0x0a, 0x02, /* MANFID */
    0x22, 4, 0, 0, 2, 0x32,          /* fn0 max512, 25MHz */
    0xff,
};
static const uint8_t function_cis[] = {
    0x20, 4, 0x7a, 0x03, 0x0a, 0x02,
    0x21, 2, 0x0c, 0,               /* SDIO FUNCID */
    0x22, 42,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, /* type1, max512 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    10, 0,                         /* enable timeout 100ms */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0xff,
};

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static unsigned get16(const uint8_t *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}

static uint32_t crc32_bytes(const uint8_t *p, size_t n)
{
    uint32_t crc = UINT32_MAX;
    unsigned bit;
    while (n--) {
        crc ^= *p++;
        for (bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1) ? UINT32_C(0xedb88320) : 0);
        }
    }
    return ~crc;
}

static PD10MT6620Packet *front(PD10MT6620Queue *q)
{
    return q->count ? &q->packet[q->head] : NULL;
}

static const PD10MT6620Packet *cfront(const PD10MT6620Queue *q)
{
    return q->count ? &q->packet[q->head] : NULL;
}

static void push(PD10MT6620Queue *q, const uint8_t *buf, size_t len, unsigned tc)
{
    PD10MT6620Packet *p = &q->packet[(q->head + q->count) % PD10_MT6620_QUEUE_MAX];
    memcpy(p->bytes, buf, len);
    p->len = len;
    p->tc = tc;
    q->count++;
}

static void pop(PD10MT6620Queue *q)
{
    q->head = (q->head + 1) % PD10_MT6620_QUEUE_MAX;
    q->count--;
}

static void function_reset(PD10MT6620 *s)
{
    s->driver_own = s->hif_irq_enabled = s->firmware_started = false;
    s->whcr = s->whier = s->whisr = s->wasr = s->wsdiocsr = 0;
    memset(s->tx_released, 0, sizeof(s->tx_released));
    s->firmware_received = 0;
    s->next_fw_seq = 1;
    memset(s->firmware_image, 0, sizeof(s->firmware_image));
    memset(s->rx, 0, sizeof(s->rx));
    memset(&s->tx, 0, sizeof(s->tx));
}

void pd10_mt6620_reset(PD10MT6620 *s)
{
    memset(s, 0, sizeof(*s));
    s->caps = 0x12; /* multi-block, interrupt during four-bit transfer */
    s->next_fw_seq = 1;
}

bool pd10_mt6620_set_fault(PD10MT6620 *s, const char *name)
{
    static const char *const names[] = {
        "none", "ownership-timeout", "fw-crc", "fw-drop-ack", "fw-bad-ack",
        "fw-bad-length", "fw-no-ready", "tx-no-credit", "rx-truncated", "cmd53-crc",
    };
    unsigned i;
    if (!name) {
        return false;
    }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (!strcmp(name, names[i])) {
            s->fault = (PD10MT6620Fault)i;
            return true;
        }
    }
    return false;
}

void pd10_mt6620_set_lab_loopback(PD10MT6620 *s, bool enabled)
{
    s->lab_loopback = enabled;
}

unsigned pd10_mt6620_block_size(const PD10MT6620 *s, unsigned fn)
{
    return fn < 2 ? s->block[fn] : 0;
}

unsigned pd10_mt6620_bus_width(const PD10MT6620 *s)
{
    return (s->bus_if & 3) == 2 ? 4 : 1;
}

static bool hif_pending(const PD10MT6620 *s)
{
    return (s->io_enable & 2) && s->hif_irq_enabled && (s->whisr & s->whier);
}

bool pd10_mt6620_irq_pending(const PD10MT6620 *s)
{
    return (s->int_enable & 3) == 3 && hif_pending(s);
}

static uint32_t fn0_read(const PD10MT6620 *s, unsigned addr, uint8_t *v)
{
    *v = 0;
    if (addr >= 0x1000 && addr < 0x1000 + sizeof(common_cis)) {
        *v = common_cis[addr - 0x1000];
    } else if (addr >= 0x1100 && addr < 0x1100 + sizeof(function_cis)) {
        *v = function_cis[addr - 0x1100];
    } else if (addr <= 0x16 || (addr >= 0x100 && addr <= 0x111)) {
        switch (addr) {
        case 0x00: *v = 0x22; break; /* CCCR1.20 / SDIO1.20 */
        case 0x01: *v = 1; break;    /* SD physical1.10, no UHS */
        case 0x02: case 0x03: *v = s->io_enable; break;
        case 0x04: *v = s->int_enable; break;
        case 0x05: *v = hif_pending(s) ? 2 : 0; break;
        case 0x07: *v = s->bus_if; break;
        case 0x08: *v = s->caps; break;
        case 0x0a: *v = 0x10; break; /* common CIS at0x1000 */
        case 0x10: *v = s->block[0]; break;
        case 0x11: *v = s->block[0] >> 8; break;
        case 0x10a: *v = 0x11; break; /* function CIS at0x1100 */
        case 0x110: *v = s->block[1]; break;
        case 0x111: *v = s->block[1] >> 8; break;
        default: break; /* defined reserved/unsupported capability bits */
        }
    } else {
        return R5_RANGE;
    }
    return 0;
}

static uint32_t fn0_write(PD10MT6620 *s, unsigned addr, uint8_t value)
{
    switch (addr) {
    case 0x02:
        if (value & ~2U) { return R5_ERROR; }
        if ((s->io_enable & 2) && !(value & 2)) { function_reset(s); }
        s->io_enable = value;
        return 0;
    case 0x04:
        if (value & ~3U) { return R5_ERROR; }
        s->int_enable = value;
        return 0;
    case 0x06:
        if (value & ~0x0fU) { return R5_ERROR; }
        if (value & 8) {
            PD10MT6620Fault fault = s->fault;
            bool loopback = s->lab_loopback;
            pd10_mt6620_reset(s);
            s->fault = fault;
            s->lab_loopback = loopback;
        } else if (value > 1) {
            return PD10_MT6620_R5_FUNCTION;
        }
        /* Function abort has no partial transaction: host discards its PIO
         * staging buffer. It must not pretend to power-cycle the firmware. */
        return 0;
    case 0x07:
        if ((value & ~0x82U) || ((value & 3) != 0 && (value & 3) != 2)) {
            return R5_ERROR;
        }
        s->bus_if = value;
        return 0;
    case 0x08:
        if ((value & ~0x20U) != 0x12) { return R5_ERROR; }
        s->caps = value;
        return 0;
    case 0x10: case 0x11: case 0x110: case 0x111: {
        unsigned fn = addr >> 8, shift = (addr & 1) * 8;
        s->block[fn] = (s->block[fn] & ~(0xffU << shift)) | (unsigned)value << shift;
        return 0;
    }
    case 0x12: case 0x13: case 0x102:
        return value ? R5_ILLEGAL : 0; /* no power selection or high speed */
    default:
        return R5_ILLEGAL;
    }
}

static bool readable_reg(unsigned addr)
{
    switch (addr) {
    case WCIR: case WHLPCR: case WSDIOCSR: case WHCR: case WHISR:
    case WHIER: case WASR: case WTSR0: case WTSR1: case WRPLR: return true;
    default: return false;
    }
}

static bool writable_reg(unsigned addr)
{
    return addr == WHLPCR || addr == WSDIOCSR || addr == WHCR || addr == WHISR || addr == WHIER;
}

static uint32_t reg_value(const PD10MT6620 *s, unsigned addr)
{
    unsigned i;
    uint32_t v = 0;
    switch (addr) {
    case WCIR: return 0x00116620U | (s->firmware_started ? 1U << 21 : 0);
    case WHLPCR: return (s->driver_own ? 1U << 8 : 0) | (s->hif_irq_enabled ? 1 : 0);
    case WSDIOCSR: return s->wsdiocsr;
    case WHCR: return s->whcr;
    case WHISR: return s->whisr;
    case WHIER: return s->whier;
    case WASR: return s->wasr;
    case WTSR0: case WTSR1:
        if (s->fault == PD10_MT6620_FAULT_TX_NO_CREDIT) { return 0; }
        for (i = 0; i < (addr == WTSR0 ? 4U : 2U); i++) {
            v |= (uint32_t)s->tx_released[i + (addr == WTSR0 ? 0 : 4)] << (8 * i);
        }
        return v;
    case WRPLR:
        for (i = 0; i < 2; i++) {
            const PD10MT6620Packet *p = cfront(&s->rx[i]);
            if (p) { v |= (uint32_t)p->len << (16 * i); }
        }
        return v;
    default: return 0; /* call only after readable_reg() */
    }
}

static uint32_t reg_write(PD10MT6620 *s, unsigned addr, uint32_t v)
{
    switch (addr) {
    case WHLPCR:
        if ((v & ~0x303U) || (v & 3) == 3 || (v & 0x300) == 0x300) { return R5_ERROR; }
        if (v & 1) { s->hif_irq_enabled = true; }
        if (v & 2) { s->hif_irq_enabled = false; }
        if (v & 0x100) { s->driver_own = false; }
        if ((v & 0x200) && !s->driver_own && s->fault != PD10_MT6620_FAULT_OWNERSHIP_TIMEOUT) {
            s->driver_own = true;
            s->whisr |= FW_OWN_BACK;
        }
        return 0;
    case WSDIOCSR:
        if (v & ~1U) { return R5_ILLEGAL; }
        s->wsdiocsr = v;
        return 0;
    case WHCR:
        if (v & ~0xf7U) { return R5_ILLEGAL; } /* no enhanced RX mode */
        s->whcr = v;
        return 0;
    case WHIER: s->whier = v; return 0;
    case WHISR:
        if (!(s->whcr & 2)) { return R5_ILLEGAL; }
        s->whisr &= ~v;
        return 0;
    default: return R5_ILLEGAL;
    }
}

uint32_t pd10_mt6620_cmd52(PD10MT6620 *s, uint32_t arg)
{
    bool write = (arg >> 31) != 0, raw = (arg & (1U << 27)) != 0;
    unsigned fn = (arg >> 28) & 7, addr = (arg >> 9) & 0x1ffff;
    uint8_t value = arg, read = 0;
    uint32_t rc;
    if (arg & ((1U << 26) | (1U << 8))) { return R5_ILLEGAL; }
    if (fn > 1) { return PD10_MT6620_R5_FUNCTION; }
    if (!fn) {
        rc = write ? fn0_write(s, addr, value) : fn0_read(s, addr, &read);
        if (!rc && write && raw) { rc = fn0_read(s, addr, &read); }
        return rc ? rc : (write && !raw ? value : read);
    }
    if (!(s->io_enable & 2)) { return R5_ERROR; }
    /* Byte access is supported only for non-destructive control registers.
     * Read-clear status/credits/FIFOs require atomic word/CMD53 operations. */
    if ((addr & ~3U) != WCIR && (addr & ~3U) != WHLPCR &&
        (addr & ~3U) != WSDIOCSR && (addr & ~3U) != WHCR && (addr & ~3U) != WHIER) {
        return R5_ILLEGAL;
    }
    if (!s->driver_own && (addr & ~3U) != WCIR && (addr & ~3U) != WHLPCR) { return R5_ERROR; }
    if (write) {
        unsigned base = addr & ~3U, shift = (addr & 3) * 8;
        uint32_t v = (uint32_t)value << shift;
        if (base != WHLPCR) {
            v |= reg_value(s, base) & ~(UINT32_C(0xff) << shift);
        }
        rc = reg_write(s, base, v);
        if (rc) { return rc; }
    }
    read = reg_value(s, addr & ~3U) >> ((addr & 3) * 8);
    return write && !raw ? value : read;
}

static bool wire_length(const PD10MT6620 *s, size_t logical, size_t physical)
{
    size_t block = s->block[1];
    if (!logical || logical >= PD10_MT6620_PACKET_MAX || physical > PD10_MT6620_PACKET_MAX) {
        return false;
    }
    /* Native kalDevPortRead also issues exact byte-mode lengths (e.g.255).
     * A full unpadded record is valid; a partial record never is. */
    if (physical == logical || physical == ((logical + 3) & ~(size_t)3)) { return true; }
    return block && block <= 512 && physical == ((logical + block - 1) / block) * block;
}

uint32_t pd10_mt6620_validate(const PD10MT6620 *s, bool write, unsigned fn,
                            unsigned addr, bool increment, size_t len)
{
    if (fn > 1) { return PD10_MT6620_R5_FUNCTION; }
    if (addr > 0x1ffff || !len || len > PD10_MT6620_PACKET_MAX) { return R5_RANGE; }
    if (!fn) { return R5_ILLEGAL; } /* CCCR/FBR/CIS use CMD52 */
    if (!(s->io_enable & 2)) { return R5_ERROR; }
    if (s->fault == PD10_MT6620_FAULT_CMD53_CRC) { return PD10_MT6620_R5_CRC; }
    if (!s->driver_own && !(addr == WCIR && !write) && addr != WHLPCR) { return R5_ERROR; }
    if (write && (addr == WTDR0 || addr == WTDR1)) {
        if (increment || (len & 3) || len < 8) { return R5_RANGE; }
        if (s->fault == PD10_MT6620_FAULT_TX_NO_CREDIT || s->tx.count >= PD10_MT6620_QUEUE_MAX) {
            return R5_ERROR;
        }
        return 0;
    }
    if (!write && (addr == WRDR0 || addr == WRDR1)) {
        const PD10MT6620Packet *p = cfront(&s->rx[addr == WRDR1]);
        if (increment || !p || !wire_length(s, p->len, len) ||
            s->fault == PD10_MT6620_FAULT_RX_TRUNCATED) { return R5_ERROR; }
        return 0;
    }
    if (!increment || len != 4 || (addr & 3)) { return R5_RANGE; }
    if (write ? !writable_reg(addr) : !readable_reg(addr)) { return R5_ILLEGAL; }
    return 0;
}

static bool zero_padding(const uint8_t *buf, size_t logical, size_t len)
{
    while (logical < len) {
        if (buf[logical++]) { return false; }
    }
    return true;
}

static void released(PD10MT6620 *s, unsigned tc)
{
    s->tx_released[tc]++;
    s->whisr |= TX_DONE;
}

static uint32_t init_packet(PD10MT6620 *s, const uint8_t *buf, size_t len, unsigned port)
{
    unsigned logical = get16(buf), cid = buf[4], seq = buf[5], status = 0;
    size_t chunk = 0;
    bool start = cid == 2;
    uint8_t ack[8] = { 8, 0, 1, 0, 0, 0, 0, 0 };
    if (port || buf[2] || buf[3] || buf[6] || buf[7] ||
        !wire_length(s, logical, len) || logical < 8 || !zero_padding(buf, logical, len)) {
        return R5_ILLEGAL;
    }
    if (s->tx_released[0] == 255) { return R5_ERROR; }
    if (cid == 1) {
        chunk = PD10_MT6620_FW_SIZE - s->firmware_received;
        if (chunk > FW_CHUNK) { chunk = FW_CHUNK; }
        if (logical < 24 || !chunk || logical != chunk + 24 || seq != s->next_fw_seq ||
            get32(buf + 8) != PD10_MT6620_FW_BASE + s->firmware_received ||
            get32(buf + 12) != chunk || get32(buf + 20) != 0x80000001U) {
            status = 1;
        } else if (get32(buf + 16) != crc32_bytes(buf + 24, chunk) ||
                   s->fault == PD10_MT6620_FAULT_FW_CRC) {
            status = 2;
        }
    } else if (start) {
        if (logical != 16 || seq != s->next_fw_seq ||
            s->firmware_received != PD10_MT6620_FW_SIZE || get32(buf + 8) || get32(buf + 12)) {
            status = 1;
        }
    } else {
        status = 4; /* vendor INIT_CMD_STATUS_UNKNOWN */
    }
    /* A valid START emits no response and needs no free RX slot. A command
     * that does emit a result must reserve capacity before changing state. */
    if ((!start || status) && s->fault != PD10_MT6620_FAULT_FW_DROP_ACK &&
        s->rx[0].count == PD10_MT6620_QUEUE_MAX) { return R5_ERROR; }
    if (status) {
        s->rejected_tx++;
    } else {
        s->accepted_tx++;
        if (start) {
            s->firmware_started = s->fault != PD10_MT6620_FAULT_FW_NO_READY;
        } else {
            memcpy(s->firmware_image + s->firmware_received, buf + 24, chunk);
            s->firmware_received += chunk;
            s->next_fw_seq++;
        }
    }
    released(s, 0);
    if ((!start || status) && s->fault != PD10_MT6620_FAULT_FW_DROP_ACK) {
        ack[3] = seq + (s->fault == PD10_MT6620_FAULT_FW_BAD_ACK);
        ack[4] = status;
        if (s->fault == PD10_MT6620_FAULT_FW_BAD_LENGTH) { ack[0] = 0; }
        push(&s->rx[0], ack, sizeof(ack), 0);
        s->whisr |= RX_DONE(0);
    }
    return 0; /* SDIO transfer can succeed while firmware rejects its command. */
}

static uint32_t runtime_packet(PD10MT6620 *s, const uint8_t *buf, size_t len, unsigned port)
{
    unsigned logical = get16(buf), tc;
    bool lab;
    if (!wire_length(s, logical, len) || logical < 8 || !zero_padding(buf, logical, len)) {
        return R5_RANGE;
    }
    lab = logical >= 16 && !buf[2] && !buf[3] && buf[4] == 0xfe &&
          !buf[6] && !buf[7] && !memcmp(buf + 8, "PD10LAB\0", 8);
    if (lab) {
        if (!s->lab_loopback || port) { return R5_ILLEGAL; }
        if (s->rx[0].count == PD10_MT6620_QUEUE_MAX || s->tx_released[0] == 255) { return R5_ERROR; }
        push(&s->rx[0], buf, logical, 0);
        s->whisr |= RX_DONE(0);
        s->lab_echoes++;
        released(s, 0);
    } else {
        /* Vendor WIFI_CMD_T: count16, etherOffset, TC/type, CID, set/query,
         * sequence, reserved. No command completion or association is invented. */
        tc = (buf[3] >> 2) & 15;
        if (buf[2] || (buf[3] & 0xc3) != 0x40 || tc > 5 || buf[5] > 1 ||
            buf[7] || port != (tc == 4)) { return R5_ILLEGAL; }
        push(&s->tx, buf, logical, tc);
    }
    s->accepted_tx++;
    return 0;
}

uint32_t pd10_mt6620_cmd53(PD10MT6620 *s, bool write, unsigned fn,
                         unsigned addr, bool increment, uint8_t *buf, size_t len)
{
    uint32_t rc = pd10_mt6620_validate(s, write, fn, addr, increment, len);
    if (rc || !buf) { return rc ? rc : R5_ERROR; }
    if (write && (addr == WTDR0 || addr == WTDR1)) {
        return s->firmware_started ? runtime_packet(s, buf, len, addr == WTDR1) :
                                    init_packet(s, buf, len, addr == WTDR1);
    }
    if (!write && (addr == WRDR0 || addr == WRDR1)) {
        unsigned port = addr == WRDR1;
        PD10MT6620Packet *p = front(&s->rx[port]);
        memset(buf, 0, len);
        memcpy(buf, p->bytes, p->len);
        pop(&s->rx[port]);
        s->consumed_rx++;
        s->whisr &= ~RX_DONE(port);
        if (s->rx[port].count) { s->whisr |= RX_DONE(port); }
        return 0;
    }
    if (write) { return reg_write(s, addr, get32(buf)); }
    put32(buf, reg_value(s, addr));
    if (addr == WHISR && !(s->whcr & 2)) { s->whisr = 0; }
    if ((addr == WTSR0 || addr == WTSR1) && s->fault != PD10_MT6620_FAULT_TX_NO_CREDIT) {
        memset(s->tx_released + (addr == WTSR0 ? 0 : 4), 0, addr == WTSR0 ? 4 : 2);
    }
    return 0;
}

uint32_t pd10_mt6620_inject_rx(PD10MT6620 *s, unsigned port, const uint8_t *buf, size_t len)
{
    if (port > 1 || !buf || !len || len >= PD10_MT6620_PACKET_MAX) { return R5_RANGE; }
    /* Explicit test injection also supplies malformed init ACKs to the real
     * firmware consumer. It changes no READY/firmware state and is never an
     * implicit response to a guest command. */
    if (!(s->io_enable & 2) || !s->driver_own || s->rx[port].count == PD10_MT6620_QUEUE_MAX) {
        return R5_ERROR;
    }
    push(&s->rx[port], buf, len, 0);
    s->whisr |= RX_DONE(port);
    return 0;
}

uint32_t pd10_mt6620_take_tx(PD10MT6620 *s, uint8_t *buf, size_t capacity, size_t *len)
{
    PD10MT6620Packet *p = front(&s->tx);
    if (!len) { return R5_ERROR; }
    *len = p ? p->len : 0;
    if (!p || !buf || capacity < p->len || s->tx_released[p->tc] == 255) { return R5_ERROR; }
    memcpy(buf, p->bytes, p->len);
    released(s, p->tc);
    pop(&s->tx);
    return 0;
}
