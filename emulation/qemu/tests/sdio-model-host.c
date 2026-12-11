/* SPDX-License-Identifier: GPL-2.0-only */
/* Actual MSDC and MT6620 C with the existing QEMU plumbing adapter. */
#define main pd10_storage_test_main
#include "msdc-model-host.c"
#undef main
#include "../../../current/payload/module/pd10-mt6620-proto.h"

static void wifi_open(PD10MSDCState *s, const char *fault, bool loopback)
{
    Error *error = NULL;
    memset(s, 0, sizeof(*s)); now = 0;
    pd10_msdc_init((Object *)s);
    s->sdio = true; s->wifi_fault = (char *)fault; s->wifi_loopback = loopback;
    pd10_msdc_realize((DeviceState *)s, &error);
    if (error) { fprintf(stderr, "Wi-Fi realize: %s\n", error->message); abort(); }
    wr(s, CFG, CFG_MODE | CFG_CKPDN | CFG_PIO | (123u << 8)); step(1000);
    assert(!(rd(s, PS) & 2));
    assert(cmd(s, 0, 0, 0, 0, false) & INT_CMDRDY);
    assert(cmd(s, 5, 0, 3, 0, false) & INT_CMDRDY);
    assert(rd(s, RESP0) == 0x90ff8000u);
    assert(cmd(s, 5, 0x00ff8000, 3, 0, false) & INT_CMDRDY);
    assert(cmd(s, 3, 0, 1, 0, false) & INT_CMDRDY);
    assert(rd(s, RESP0) == 0x10000);
    assert(cmd(s, 7, 0x10000, 7, 0, false) & INT_CMDRDY);
    assert(!(rd(s, STS) & 1));
}
static void wifi_close(PD10MSDCState *s)
{ pd10_msdc_finalize((Object *)s); free(s->irq); }
static uint32_t direct(PD10MSDCState *s, bool write, unsigned fn, unsigned addr, uint8_t value)
{
    assert(cmd(s, 52, (write ? 1u << 31 : 0) | (fn << 28) | (addr << 9) | value,
               1, 0, false) & INT_CMDRDY);
    return rd(s, RESP0);
}
static void wifi_enable(PD10MSDCState *s)
{
    assert(!(direct(s, true, 0, 2, 2) & 0xcb00));
    assert(direct(s, false, 0, 3, 0) == 2);
    assert(!(direct(s, true, 0, 0x110, 0) & 0xcb00));
    assert(!(direct(s, true, 0, 0x111, 1) & 0xcb00));
    assert(direct(s, false, 0, 0x111, 0) == 1);
}
static uint32_t start53(PD10MSDCState *s, bool write, unsigned addr, bool inc, unsigned len)
{
    unsigned block = len > 512 ? 256 : len;
    unsigned count = len > 512 ? len / 256 : 1;
    assert(block && (!(len > 512) || len % 256 == 0));
    uint32_t arg = (write ? 1u << 31 : 0) | (1u << 28) |
                   (inc ? 1u << 26 : 0) | (addr << 9) |
                   (len > 512 ? (1u << 27) | count : len & 511);
    wr(s, INT, ~0u); wr(s, ARG, arg); wr(s, BLKNUM, count);
    wr(s, CMD, 53 | (1u << 7) | (count > 1 ? 1u << 12 : 1u << 11) |
                (block << 16) | (write ? 1u << 13 : 0));
    step(1000); assert(rd(s, INT) & INT_CMDRDY);
    return rd(s, RESP0);
}
static void send_pio(PD10MSDCState *s, const uint8_t *p, unsigned n, unsigned access)
{
    unsigned sent = 0;
    while (sent < n) {
        unsigned room = FIFO_SIZE - ((rd(s, FIFOCS) >> 16) & 255);
        unsigned width = MIN(access, MIN(room, n - sent));
        if (!width) { step(1000); continue; }
        uint32_t v = 0;
        for (unsigned j = 0; j < width; j++) v |= (uint32_t)p[sent + j] << (8 * j);
        pd10_msdc_write(s, TXDATA, v, width); sent += width;
    }
    step(1000);
}
static uint32_t reg_read(PD10MSDCState *s, unsigned addr)
{
    uint8_t p[4]; assert(start53(s, false, addr, true, 4) == 0);
    assert(drain(s, p, 4, 4) == 4); assert(rd(s, INT) & INT_XFER);
    return pd10_fw_get32(p);
}
static void reg_write(PD10MSDCState *s, unsigned addr, uint32_t value)
{
    uint8_t p[4]; pd10_fw_put32(p, value);
    assert(start53(s, true, addr, true, 4) == 0); send_pio(s, p, 4, 4);
    assert(rd(s, INT) & INT_XFER); assert(!(rd(s, INT) & (INT_DATTO | INT_DATCRC)));
}
static void download(PD10MSDCState *s)
{
    uint8_t src[PD10_FW_CHUNK], p[PD10_FW_WIRE], ack[8];
    wifi_enable(s); reg_write(s, 4, 0x200); assert(reg_read(s, 4) & 0x100);
    for (unsigned off = 0, seq = 1; off < PD10_FW_SIZE; off += PD10_FW_CHUNK, seq++) {
        for (unsigned j = 0; j < sizeof(src); j++) src[j] = (uint8_t)(off / 2048 + j * 7);
        unsigned len = pd10_fw_download(p, src, off, seq); assert(len);
        assert(start53(s, true, 0x28, false, len) == 0);
        send_pio(s, p, len, 4); assert(rd(s, INT) & INT_XFER);
        assert(!(rd(s, STS) & 1)); assert(rd(s, PS) & (1u << 16));
        assert((reg_read(s, 0x48) & 0xffff) == 8);
        assert(start53(s, false, 0x30, false, 8) == 0);
        assert(drain(s, ack, 8, 4) == 8); assert(pd10_fw_ack_ok(ack, 8, seq));
        assert(!(reg_read(s, 0) & (1u << 21)));
        if (seq % 8 == 0) assert((reg_read(s, 0x20) & 255) == 8);
    }
    unsigned len = pd10_fw_start(p, (PD10_FW_SIZE + PD10_FW_CHUNK - 1) / PD10_FW_CHUNK + 1);
    assert(len == 16); assert(start53(s, true, 0x28, false, len) == 0);
    send_pio(s, p, len, 4); assert(rd(s, INT) & INT_XFER);
    assert(reg_read(s, 0) & (1u << 21));
}
static void enumeration(void)
{
    PD10MSDCState s; wifi_open(&s, "none", false);
    assert(direct(&s, false, 0, 0, 0) <= 0x32);
    assert(direct(&s, false, 2, 0, 0) & PD10_MT6620_R5_FUNCTION);
    assert(start53(&s, false, 0, true, 4) & PD10_MT6620_R5_ERROR);
    wifi_enable(&s); assert((reg_read(&s, 0) & 0xffff) == 0x6620);
    assert(!(reg_read(&s, 0) & (1u << 21)));
    assert(cmd(&s, 17, 0, 1, 1, false) & INT_CMDTMO);
    assert(!(rd(&s, INT) & INT_XFER));
    wifi_close(&s); puts("PASS SDIO CMD5/3/7, CCCR/function gating, R5 and memory rejection");
}
static void firmware_and_loopback(void)
{
    PD10MSDCState s; uint8_t p[4096], out[4096];
    wifi_open(&s, "none", true); download(&s);
    reg_read(&s, 0x20);
    assert(!(direct(&s, true, 0, 4, 3) & 0xcb00));
    reg_write(&s, 0x14, 2); reg_write(&s, 4, 1);
    wr(&s, SDC_CFG, SDC_SDIO_IRQ | (1u << 19)); wr(&s, INTEN, INT_SDIO);
    for (unsigned width = 1; width <= 4; width *= 2) {
        for (unsigned size = 16; size <= 4096; size *= 2) {
            unsigned logical = size == 4096 ? 4092 : size;
            memset(p, 0, size); p[0] = logical; p[1] = logical >> 8; p[4] = 0xfe; p[5] = width;
            memcpy(p + 8, "PD10LAB", 8);
            for (unsigned j = 16; j < logical; j++) p[j] = (uint8_t)(j * 17 + width);
            assert(start53(&s, true, 0x28, false, size) == 0);
            send_pio(&s, p, size, width); assert(rd(&s, INT) & INT_XFER);
            assert(rd(&s, INT) & INT_SDIO); assert(*s.irq == 1);
            wr(&s, INT, INT_SDIO); assert(rd(&s, INT) & INT_SDIO);
            assert((reg_read(&s, 0x48) & 0xffff) == logical);
            assert(start53(&s, false, 0x30, false, size) == 0);
            assert(drain(&s, out, size, width) == size); assert(!memcmp(p, out, size));
            assert(!(rd(&s, STS) & 1));
            reg_read(&s, 0x10); wr(&s, INT, ~0u); assert(*s.irq == 0);
            assert((reg_read(&s, 0x20) & 255) == 1);
        }
    }
    wifi_close(&s); puts("PASS full CRC/ACK firmware download, gated READY, PIO 1/2/4, 16..4096-byte lab echo and IRQ");
}
static void partial_and_geometry(void)
{
    PD10MSDCState s; uint8_t src[2048] = {0}, p[PD10_FW_WIRE];
    wifi_open(&s, "none", false); wifi_enable(&s); reg_write(&s, 4, 0x200);
    unsigned n = pd10_fw_download(p, src, 0, 1); assert(n == 2304);
    assert(start53(&s, true, 0x28, false, n) == 0);
    wr(&s, TXDATA, pd10_fw_get32(p)); step(1000);
    assert(s.wifi.firmware_received == 0); assert(!(rd(&s, INT) & INT_XFER));
    wr(&s, CFG, rd(&s, CFG) | CFG_RST); step(1000);
    assert(s.wifi.driver_own && s.wifi.firmware_received == 0);
    assert(start53(&s, true, 0x28, false, n) == 0);
    wr(&s, TXDATA, pd10_fw_get32(p));
    assert(!(direct(&s, true, 0, 6, 1) & 0xcb00));
    assert(!(rd(&s, STS) & 1));
    assert(s.wifi.driver_own && s.wifi.firmware_received == 0);
    assert(start53(&s, true, 0x28, false, n) == 0); send_pio(&s, p, n, 4);
    assert(rd(&s, INT) & INT_XFER); assert(s.wifi.firmware_received == 2048);
    wr(&s, SDC_CFG, 1u << 16); assert(start53(&s, false, 0, true, 4) == 0);
    assert(rd(&s, INT) & INT_DATCRC); assert(!(rd(&s, INT) & INT_XFER));
    assert(!(rd(&s, FIFOCS) & 255)); wr(&s, SDC_CFG, 0);
    assert((reg_read(&s, 0) & 0xffff) == 0x6620);
    wr(&s, INT, ~0u); wr(&s, ARG, (1u << 28) | (0x30u << 9)); wr(&s, BLKNUM, 1);
    wr(&s, CMD, 53 | (1u << 7) | (1u << 11) | (4u << 16)); step(1000);
    assert(rd(&s, RESP0) & PD10_MT6620_R5_RANGE); assert(!(rd(&s, INT) & INT_XFER));
    assert(!(direct(&s, true, 0, 6, 8) & 0xcb00));
    assert(!s.wifi.firmware_received && !s.wifi.driver_own && !s.wifi.firmware_started);
    assert(cmd(&s, 5, 0x00ff8000, 3, 0, false) & INT_CMDRDY);
    assert(cmd(&s, 3, 0, 1, 0, false) & INT_CMDRDY);
    assert(cmd(&s, 7, 0x10000, 7, 0, false) & INT_CMDRDY);
    wifi_close(&s); puts("PASS partial PIO abort/retry, preserved ownership, width/count errors and card reset");
}
static void wifi_faults(void)
{
    PD10MSDCState s;
    wifi_open(&s, "ownership-timeout", false); wifi_enable(&s); reg_write(&s, 4, 0x200);
    assert(!(reg_read(&s, 4) & 0x100)); assert(!(reg_read(&s, 0) & (1u << 21)));
    wifi_close(&s);
    wifi_open(&s, "cmd53-crc", false); wifi_enable(&s);
    assert(start53(&s, false, 0, true, 4) & PD10_MT6620_R5_CRC);
    assert(!(rd(&s, INT) & INT_XFER)); assert(!(rd(&s, FIFOCS) & 255));
    wifi_close(&s); puts("PASS injected ownership denial and CMD53 R5 CRC without false completion");
}
#ifndef PD10_SDIO_TEST_MAIN
#define PD10_SDIO_TEST_MAIN main
#endif
int PD10_SDIO_TEST_MAIN(void)
{
    enumeration(); partial_and_geometry(); firmware_and_loopback(); wifi_faults();
    puts("PASS: four groups of real MSDC + MT6620 C integration tests; not QEMU boot or RF");
    return 0;
}
