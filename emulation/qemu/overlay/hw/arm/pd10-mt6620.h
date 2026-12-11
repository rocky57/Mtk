/* SPDX-License-Identifier: GPL-2.0-only */
/* Pure-C MT6620 SDIO/HIF protocol model. No firmware CPU, RF or association. */
#ifndef PD10_MT6620_MODEL_H
#define PD10_MT6620_MODEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PD10_MT6620_R5_CRC       (UINT32_C(1) << 15)
#define PD10_MT6620_R5_ILLEGAL   (UINT32_C(1) << 14)
#define PD10_MT6620_R5_ERROR     (UINT32_C(1) << 11)
#define PD10_MT6620_R5_FUNCTION  (UINT32_C(1) << 9)
#define PD10_MT6620_R5_RANGE     (UINT32_C(1) << 8)
#define PD10_MT6620_FW_BASE     UINT32_C(0x10008000)
#define PD10_MT6620_FW_SIZE     159280U
#define PD10_MT6620_PACKET_MAX  4096U
#define PD10_MT6620_QUEUE_MAX   8U

typedef enum PD10MT6620Fault {
    PD10_MT6620_FAULT_NONE,
    PD10_MT6620_FAULT_OWNERSHIP_TIMEOUT,
    PD10_MT6620_FAULT_FW_CRC,
    PD10_MT6620_FAULT_FW_DROP_ACK,
    PD10_MT6620_FAULT_FW_BAD_ACK,
    PD10_MT6620_FAULT_FW_BAD_LENGTH,
    PD10_MT6620_FAULT_FW_NO_READY,
    PD10_MT6620_FAULT_TX_NO_CREDIT,
    PD10_MT6620_FAULT_RX_TRUNCATED,
    PD10_MT6620_FAULT_CMD53_CRC,
} PD10MT6620Fault;

typedef struct PD10MT6620Packet {
    size_t len;
    unsigned tc;
    uint8_t bytes[PD10_MT6620_PACKET_MAX];
} PD10MT6620Packet;

typedef struct PD10MT6620Queue {
    unsigned head, count;
    PD10MT6620Packet packet[PD10_MT6620_QUEUE_MAX];
} PD10MT6620Queue;

typedef struct PD10MT6620 {
    uint8_t io_enable, int_enable, bus_if, caps;
    uint16_t block[2];
    bool driver_own, hif_irq_enabled, firmware_started, lab_loopback;
    uint32_t whcr, whier, whisr, wasr, wsdiocsr;
    uint8_t tx_released[6];
    uint32_t firmware_received;
    uint8_t next_fw_seq;
    uint8_t firmware_image[PD10_MT6620_FW_SIZE];
    PD10MT6620Queue rx[2], tx;
    PD10MT6620Fault fault;
    uint64_t accepted_tx, rejected_tx, consumed_rx, lab_echoes;
} PD10MT6620;

/* reset() accepts uninitialized storage, clears all state and selects no fault.
 * Board reset must reapply properties. CMD52 card reset preserves properties. */
void pd10_mt6620_reset(PD10MT6620 *s);
bool pd10_mt6620_set_fault(PD10MT6620 *s, const char *name);
void pd10_mt6620_set_lab_loopback(PD10MT6620 *s, bool enabled);
unsigned pd10_mt6620_block_size(const PD10MT6620 *s, unsigned fn);
unsigned pd10_mt6620_bus_width(const PD10MT6620 *s);
bool pd10_mt6620_irq_pending(const PD10MT6620 *s);

/* CMD52 returns R5 errors or byte data in low 8 bits. CMD53 and validate return
 * only R5 error flags (0=success). validate never modifies state or packets.
 * The host must commit a complete CMD53 write once, after receiving all PIO
 * bytes. A read atomically copies the complete transfer and applies read-clear
 * side effects once. No partial commit, split FIFO packets or fake short read. */
uint32_t pd10_mt6620_cmd52(PD10MT6620 *s, uint32_t arg);
uint32_t pd10_mt6620_validate(const PD10MT6620 *s, bool write, unsigned fn,
                            unsigned addr, bool increment, size_t len);
uint32_t pd10_mt6620_cmd53(PD10MT6620 *s, bool write, unsigned fn,
                         unsigned addr, bool increment, uint8_t *buf, size_t len);

/* Explicit lab interfaces: payloads are complete HIF records, never RF frames
 * from a real AP. inject_rx queues bytes; take_tx observes an accepted runtime
 * packet and releases one TX credit. Failed/short takes do not dequeue. */
uint32_t pd10_mt6620_inject_rx(PD10MT6620 *s, unsigned port,
                             const uint8_t *buf, size_t len);
uint32_t pd10_mt6620_take_tx(PD10MT6620 *s, uint8_t *buf, size_t capacity,
                           size_t *len);

/* Optional synthetic loopback, disabled by reset. TX record: LE16 byte count,
 * bytes2..3=0, CID byte4=0xfe, sequence byte5, bytes6..7=0,
 * bytes8..15="PD10LAB\0", optional bytes16..end. Count excludes zero SDIO
 * padding. RX0 returns the exact logical record. This is not a vendor command,
 * scan result, WLAN association, cryptographic firmware validation or RF. */
#endif
