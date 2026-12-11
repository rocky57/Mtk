/* SPDX-License-Identifier: GPL-2.0-only */
/* Host boundaries for unchanged vendor functions and the production SDIO
 * port bodies. All device transactions reach the actual MT6620 model C.
 * Queue locks, allocation and time below are host test implementations;
 * they are not a Linux kernel or firmware execution environment. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pd10-mt6620.h"

typedef uint8_t UINT_8, *PUINT_8, u8;
typedef uint16_t UINT_16;
typedef uint32_t UINT_32, *PUINT_32, WLAN_STATUS;
typedef int32_t INT_32;
typedef bool BOOLEAN, BOOL;
typedef void VOID, *PVOID;
#define IN
#define OUT
#define TRUE true
#define FALSE false
#define BIT(n) (1u << (n))
#define BITS(lo, hi) ((UINT32_MAX >> (31u - (hi))) & (UINT32_MAX << (lo)))
#define MT6620 1
#define CFG_ENABLE_FW_DOWNLOAD 1
#define CFG_ENABLE_FW_DOWNLOAD_ACK 1
#define CFG_ENABLE_FW_ENCRYPTION 1
#define CFG_HIF_STATISTICS 1
#define CFG_TX_MAX_PKT_NUM 4
#define MTK_WCN_HIF_SDIO 0
#define DBG 0
#define TC0_INDEX 0
#define TC1_INDEX 1
#define TC2_INDEX 2
#define TC3_INDEX 3
#define TC4_INDEX 4
#define TC5_INDEX 5
#define TC_NUM 6
#define NIC_TX_BUFF_COUNT_TC0 6
#define NIC_TX_BUFF_COUNT_TC1 8
#define NIC_TX_BUFF_COUNT_TC2 8
#define NIC_TX_BUFF_COUNT_TC3 8
#define NIC_TX_BUFF_COUNT_TC4 4
#define NIC_TX_BUFF_COUNT_TC5 2
#define NIC_TX_INIT_BUFF_COUNT_TC0 8
#define NIC_TX_INIT_BUFF_COUNT_TC1 0
#define NIC_TX_INIT_BUFF_COUNT_TC2 0
#define NIC_TX_INIT_BUFF_COUNT_TC3 0
#define NIC_TX_INIT_BUFF_COUNT_TC4 0
#define NIC_TX_INIT_BUFF_COUNT_TC5 0
#define NIC_TX_RESOURCE_POLLING_TIMEOUT 256
#define NIC_TX_RESOURCE_POLLING_DELAY_MSEC 50
#define RX_RESPONSE_TIMEOUT 1000
#define WLAN_STATUS_SUCCESS 0
#define WLAN_STATUS_FAILURE 1
#define WLAN_STATUS_RESOURCES 2
#define INIT_CMD_ID_DOWNLOAD_BUF 1
#define INIT_CMD_ID_WIFI_START 2
#define INIT_EVENT_ID_CMD_RESULT 1
#define DOWNLOAD_BUF_ACK_OPTION BIT(31)
#define DOWNLOAD_BUF_ENCRYPTION_MODE BIT(0)
#define ALIGN_4(n) (((n) + 3u) & ~3u)
#define roundup(n, step) ((((n) + (step) - 1) / (step)) * (step))
#define MCR_WTDR0 0x28
#define MCR_WTDR1 0x2c
#define MCR_WRDR0 0x30
#define MCR_WRDR1 0x34
#define MCR_WRPLR 0x48
#define MCR_WTSR0 0x20
#define MCR_WTSR1 0x24
#define ADAPTER_FLAG_HW_ERR BIT(0)
#define ACPI_STATE_D3 3
#define GFP_KERNEL 0
#define __KAL_INLINE__ static inline
#define DATA_STRUC_INSPECTING_ASSERT(condition) _Static_assert(condition, "vendor HIF layout")
#include "wifi-vendor-hif-tx.h"
#define ETHER_HEADER_LEN 14
#define ETHER_TYPE_LEN 2
#define ETH_HLEN 14
#define COMMAND_TYPE_GENERAL_IOCTL 0
#define COMMAND_TYPE_SECURITY_FRAME 2
#define COMMAND_TYPE_MANAGEMENT_FRAME 3
#define TX_PACKET_MGMT 2
/* Shipping non-debug code must not rely on vendor ASSERT. */
#define ASSERT(condition) ((void)0)
#define DEBUGFUNC(name) ((void)0)
/* Like Linux no_printk: retain checked operand references, but never evaluate
 * them or emit a log. Erasing the tuple makes vendor counters used only by
 * DBGLOG appear unused-but-set to Clang (notably nicRxWaitResponse's i). */
#define DBGLOG(module, level, arguments) \
    do { if (0) (void)printf arguments; } while (0)
#define DBGLOG_MEM8(module, level, bytes, length) ((void)0)
#define KAL_SPIN_LOCK_DECLARATION()
#define KAL_ACQUIRE_SPIN_LOCK(adapter, lock) ((void)0)
#define KAL_RELEASE_SPIN_LOCK(adapter, lock) ((void)0)
#define pr_err(...) ((void)fprintf(stderr, __VA_ARGS__))
#define dev_err_ratelimited(device, ...) ((void)fprintf(stderr, __VA_ARGS__))

typedef struct { uintptr_t links[2]; } QUE_ENTRY_T, *P_QUE_ENTRY_T;
typedef void *P_NATIVE_PACKET;
typedef struct {
    QUE_ENTRY_T entry;
    UINT_32 tag;
    UINT_16 u2FrameLength, u2PalLLH, u2AclSN;
    UINT_8 ucUserPriority, ucMacHeaderLength, ucLlcLength, ucTC, ucPacketType;
    UINT_8 ucStaRecIndex, ucPsForwardingType, ucPsSessionID, ucFormatID;
    UINT_8 ucNetworkType, ucTxSeqNum, eSrc;
    bool fgIsBurstEnd, fgIs802_1x, fgIs802_11, fgIsBIP, fgIsBasicRate;
    void *prPacket, *pfTxDoneHandler;
} MSDU_INFO_T, *P_MSDU_INFO_T;
typedef struct { UINT_32 u4NumElem; } QUEUE_T;
typedef struct {
    UINT_8 aucFreeBufferCount[TC_NUM], aucMaxNumOfBuffer[TC_NUM];
} TX_TCQ_STATUS_T;
typedef struct {
    PUINT_8 pucTxCoalescingBufPtr, pucTxCached;
    UINT_32 u4TxCachedSize;
    TX_TCQ_STATUS_T rTc;
    QUEUE_T rFreeMsduInfoList, rTxMgmtTxingQueue;
    int i4TxMgmtPendingNum, i4PendingFwdFrameCount;
    UINT_32 u4TotalTxAccessNum, u4TotalTxPacketNum;
} TX_CTRL_T, *P_TX_CTRL_T;
struct sdio_func { unsigned cur_blksize; int dev; };
typedef struct { struct sdio_func *func; } GL_HIF_INFO_T, *P_GL_HIF_INFO_T;
typedef struct { GL_HIF_INFO_T rHifInfo; } GLUE_INFO_T, *P_GLUE_INFO_T;
typedef struct {
    TX_CTRL_T rTxCtrl;
    PUINT_8 pucCoalescingBufCached;
    UINT_32 u4CoalescingBufCachedSize;
    P_GLUE_INFO_T prGlueInfo;
    unsigned u4HwFlags, rAcpiState;
    UINT_8 cmd_sequence;
} ADAPTER_T, *P_ADAPTER_T;
typedef struct {
    /* Preserve queue/type/length/pointer order from include/nic/cmd_buf.h:
     * wlanConfigWifiFunc clears the 16-byte command metadata prefix. */
    QUE_ENTRY_T rQueEntry;
    UINT_32 eCmdType;
    UINT_16 u2InfoBufLen;
    PUINT_8 pucInfoBuffer;
    P_NATIVE_PACKET prPacket;
    UINT_8 ucStaRecIndex, eNetworkType;
} CMD_INFO_T, *P_CMD_INFO_T;
/* Command wire layout from pinned include/nic_cmd_event.h. */
typedef struct {
    UINT_16 u2TxByteCount_UserPriority;
    UINT_8 ucEtherTypeOffset, ucResource_PktType_CSflags;
    UINT_8 ucCID, ucSetQuery, ucSeqNum, aucReserved2;
    UINT_8 aucBuffer[0];
} WIFI_CMD_T, *P_WIFI_CMD_T;
typedef struct {
    UINT_8 ucCID, ucSeqNum;
    UINT_16 u2Reserved;
    UINT_8 aucBuffer[0];
} INIT_WIFI_CMD_T;
typedef struct {
    UINT_16 u2TxByteCount;
    UINT_8 ucEtherTypeOffset, ucCSflags;
    INIT_WIFI_CMD_T rInitWifiCmd;
} INIT_HIF_TX_HEADER_T, *P_INIT_HIF_TX_HEADER_T;
typedef struct {
    UINT_32 u4Address, u4Length, u4CRC32, u4DataMode;
    UINT_8 aucBuffer[0];
} INIT_CMD_DOWNLOAD_BUF, *P_INIT_CMD_DOWNLOAD_BUF;
typedef struct { UINT_32 u4Override, u4Address; } INIT_CMD_WIFI_START, *P_INIT_CMD_WIFI_START;
typedef struct {
    UINT_16 u2RxByteCount;
    UINT_8 ucEID, ucSeqNum, aucBuffer[0];
} INIT_WIFI_EVENT_T;
typedef struct { INIT_WIFI_EVENT_T rInitWifiEvent; } INIT_HIF_RX_HEADER_T, *P_INIT_HIF_RX_HEADER_T;
typedef struct { UINT_8 ucStatus, aucReserved[3]; } INIT_EVENT_CMD_RESULT, *P_INIT_EVENT_CMD_RESULT;
_Static_assert(sizeof(INIT_HIF_TX_HEADER_T) == 8, "vendor TX header");
_Static_assert(sizeof(INIT_CMD_DOWNLOAD_BUF) == 16, "vendor download header");
_Static_assert(sizeof(INIT_HIF_RX_HEADER_T) + sizeof(INIT_EVENT_CMD_RESULT) == 8, "vendor ACK");

#define QUEUE_INITIALIZE(queue) ((queue)->u4NumElem = 0)
#define QUEUE_INSERT_TAIL(queue, entry) ((queue)->u4NumElem++)
#define qmInit(adapter) ((void)0)
#define TX_RESET_ALL_CNTS(ctrl) ((void)0)
#define kalMemZero(destination, count) memset((destination), 0, (count))
/* Security and management frame branches are compiled for fixture integrity,
 * but are outside these normal-command tests. Fail if accidentally entered. */
#define kalCopyFrame(glue, packet, output) ((void)(glue), (void)(packet), (void)(output), abort())
#define cnmMgtPktFree(adapter, info) ((void)(adapter), (void)(info), abort())
#define GLUE_DEC_REF_CNT(counter) (--(counter))

static PD10MT6620 model;
static ADAPTER_T adapter;
static GLUE_INFO_T glue;
static struct sdio_func function;
static MSDU_INFO_T msdu[CFG_TX_MAX_PKT_NUM];
static _Alignas(4) UINT_8 coalescing[4096];
static bool fgIsBusAccessFailed, removed, fail_alloc, fail_port_read;
static unsigned allocated, freed, claim_depth, tx_writes, rx_reads, register_reads;
static UINT_32 tick;
static unsigned delayed_ms;
static UINT_8 last_wire[4096];
static unsigned last_wire_len, last_wire_port;

static void observed_copy(void *destination, const void *source, size_t count)
{
    if (!destination) {
        assert(tx_writes == 0);
        fputs("regression: NULL destination before SDIO\n", stderr);
        exit(97);
    }
    assert(source != NULL);
    memcpy(destination, source, count);
}
#define kalMemCopy(destination, source, count) observed_copy((destination), (source), (count))
static void *kmalloc(size_t count, int flags) { (void)flags; return fail_alloc ? NULL : malloc(count); }
static void *kzalloc(size_t count, int flags) { (void)flags; return fail_alloc ? NULL : calloc(1, count); }
#define kfree(pointer) free(pointer)
static void sdio_claim_host(struct sdio_func *f) { assert(f == &function); claim_depth++; }
static void sdio_release_host(struct sdio_func *f) { assert(f == &function && claim_depth); claim_depth--; }
static int sdio_writesb(struct sdio_func *f, unsigned port, const void *bytes, unsigned length)
{
    assert(f == &function && claim_depth && length <= sizeof last_wire);
    tx_writes++;
    last_wire_len = length;
    last_wire_port = port;
    memcpy(last_wire, bytes, length);
    return pd10_mt6620_cmd53(&model, true, 1, port, false, (uint8_t *)bytes, length) ? -5 : 0;
}
static int sdio_readsb(struct sdio_func *f, void *bytes, unsigned port, unsigned length)
{
    assert(f == &function && claim_depth);
    rx_reads++;
    if (fail_port_read) return -5;
    return pd10_mt6620_cmd53(&model, false, 1, port, false, bytes, length) ? -5 : 0;
}
static BOOL kalDevRegRead(P_GLUE_INFO_T g, unsigned addr, UINT_32 *value)
{
    UINT_8 bytes[4];
    assert(g == &glue);
    register_reads++;
    if (pd10_mt6620_cmd53(&model, false, 1, addr, true, bytes, sizeof bytes)) return false;
    *value = (UINT_32)bytes[0] | ((UINT_32)bytes[1] << 8) | ((UINT_32)bytes[2] << 16) | ((UINT_32)bytes[3] << 24);
    return true;
}
static void register_write(unsigned addr, UINT_32 value)
{
    UINT_8 bytes[4] = {value, value >> 8, value >> 16, value >> 24};
    assert(pd10_mt6620_cmd53(&model, true, 1, addr, true, bytes, 4) == 0);
}
static UINT_32 register_read(unsigned addr)
{
    UINT_32 value = 0;
    assert(kalDevRegRead(&glue, addr, &value));
    return value;
}
static UINT_32 kalGetTimeTick(void) { return tick++; }
static void kalUdelay(unsigned us) { tick += (us + 999) / 1000; }
static void kalMsleep(unsigned ms) { delayed_ms += ms; tick += ms; }
static BOOLEAN kalIsCardRemoved(P_GLUE_INFO_T g) { assert(g == &glue); return removed; }
static UINT_8 nicIncreaseCmdSeqNum(P_ADAPTER_T a) { return ++a->cmd_sequence; }
static P_CMD_INFO_T cmdBufAllocateCmdInfo(P_ADAPTER_T a, unsigned length)
{
    P_CMD_INFO_T c;
    assert(a == &adapter && length <= sizeof coalescing);
    if (fail_alloc) return NULL;
    c = calloc(1, sizeof *c);
    assert(c);
    c->pucInfoBuffer = calloc(1, length);
    assert(c->pucInfoBuffer);
    allocated++;
    return c;
}
static void cmdBufFreeCmdInfo(P_ADAPTER_T a, P_CMD_INFO_T c)
{
    assert(a == &adapter && c);
    free(c->pucInfoBuffer);
    free(c);
    freed++;
}

VOID nicTxInitialize(P_ADAPTER_T);
WLAN_STATUS nicTxResetResource(P_ADAPTER_T);
WLAN_STATUS nicTxInitResetResource(P_ADAPTER_T);
WLAN_STATUS nicTxAcquireResource(P_ADAPTER_T, UINT_8);
BOOLEAN nicTxReleaseResource(P_ADAPTER_T, UINT_8 *);
WLAN_STATUS nicTxPollingResource(P_ADAPTER_T, UINT_8);
WLAN_STATUS nicTxInitCmd(P_ADAPTER_T, P_CMD_INFO_T, UINT_8);
WLAN_STATUS nicTxCmd(P_ADAPTER_T, P_CMD_INFO_T, UINT_8);
WLAN_STATUS nicRxWaitResponse(P_ADAPTER_T, UINT_8, PUINT_8, UINT_32, PUINT_32);
WLAN_STATUS wlanImageSectionDownloadStatus(P_ADAPTER_T, UINT_8);
UINT_32 wlanCRC32(PUINT_8, UINT_32);
BOOL kalDevPortRead(P_GLUE_INFO_T, UINT_16, UINT_16, PUINT_8, UINT_16);
BOOL kalDevPortWrite(P_GLUE_INFO_T, UINT_16, UINT_16, PUINT_8, UINT_16);

#include "wifi-vendor-hal.h"
