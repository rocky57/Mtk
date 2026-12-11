/* SPDX-License-Identifier: GPL-2.0-only */
/* Host boundary model for the real vendor nicTxInitialize/nicTxInitCmd.
 * Queue/spin-lock/resource operations are reduced to bookkeeping; the
 * command bytes and HIF write are observed. This does not emulate SDIO/RF.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t UINT_8, *PUINT_8;
typedef uint16_t UINT_16;
typedef uint32_t UINT_32, WLAN_STATUS;
typedef void VOID, *PVOID;
#define IN
#define CFG_TX_MAX_PKT_NUM 4
#define CFG_HIF_STATISTICS 1
#define TC0_INDEX 0
#define TC4_INDEX 4
#define WLAN_STATUS_SUCCESS 0
#define WLAN_STATUS_FAILURE 1
#define ALIGN_4(n) (((n) + 3u) & ~3u)
#define TFCB_FRAME_PAD_TO_DW(n) ALIGN_4(n)
#define HIF_TX_HDR_TX_BYTE_COUNT_MASK 0x0fffu
/* The deployed nondebug build must be safe without vendor ASSERTs. */
#define ASSERT(condition) ((void)0)
#define DEBUGFUNC(name) ((void)0)
#define KAL_SPIN_LOCK_DECLARATION()
#define KAL_ACQUIRE_SPIN_LOCK(adapter, lock) ((void)0)
#define KAL_RELEASE_SPIN_LOCK(adapter, lock) ((void)0)
#define pr_err(...) ((void)fprintf(stderr, __VA_ARGS__))

typedef struct { UINT_32 unused; } QUE_ENTRY_T, *P_QUE_ENTRY_T;
typedef struct { QUE_ENTRY_T entry; UINT_32 tag; } MSDU_INFO_T, *P_MSDU_INFO_T;
typedef struct { UINT_32 u4NumElem; } QUEUE_T;
typedef struct {
    PUINT_8 pucTxCoalescingBufPtr, pucTxCached;
    UINT_32 u4TxCachedSize;
    QUEUE_T rFreeMsduInfoList, rTxMgmtTxingQueue;
    int i4TxMgmtPendingNum, i4PendingFwdFrameCount;
    UINT_32 u4TotalTxAccessNum, u4TotalTxPacketNum;
} TX_CTRL_T, *P_TX_CTRL_T;
typedef struct {
    TX_CTRL_T rTxCtrl;
    PUINT_8 pucCoalescingBufCached;
    UINT_32 u4CoalescingBufCachedSize;
} ADAPTER_T, *P_ADAPTER_T;
typedef struct {
    PUINT_8 pucInfoBuffer;
    UINT_16 u2InfoBufLen;
} CMD_INFO_T, *P_CMD_INFO_T;
/* Field layout from include/nic_init_cmd_event.h at the same vendor pin. */
typedef struct {
    UINT_8 ucCID, ucSeqNum;
    UINT_16 u2Reserved;
} INIT_WIFI_CMD_T;
typedef struct {
    UINT_16 u2TxByteCount;
    UINT_8 ucEtherTypeOffset, ucCSflags;
    INIT_WIFI_CMD_T rInitWifiCmd;
} INIT_HIF_TX_HEADER_T, *P_INIT_HIF_TX_HEADER_T;
_Static_assert(sizeof(INIT_HIF_TX_HEADER_T) == 8, "vendor init header size");

#define QUEUE_INITIALIZE(queue) ((queue)->u4NumElem = 0)
#define QUEUE_INSERT_TAIL(queue, entry) ((queue)->u4NumElem++)
#define nicTxResetResource(adapter) ((void)0)
#define qmInit(adapter) ((void)0)
#define TX_RESET_ALL_CNTS(ctrl) ((void)0)
#define kalMemZero(destination, count) memset((destination), 0, (count))

static unsigned copy_calls, write_calls;
static UINT_32 written_port, written_length, written_capacity;
static _Alignas(4) UINT_8 written_bytes[4096];
static void observed_copy(void *destination, const void *source, size_t count)
{
    if (!destination) {
        fputs("regression: NULL destination before HIF\n", stderr);
        exit(97);
    }
    assert(source != NULL);
    copy_calls++;
    memcpy(destination, source, count);
}
#define kalMemCopy(destination, source, count) observed_copy((destination), (source), (count))
static void observed_hif(P_ADAPTER_T adapter, UINT_32 port, UINT_32 length,
                         PUINT_8 bytes, UINT_32 capacity)
{
    assert(adapter != NULL);
    assert(bytes != NULL);
    assert(length <= capacity);
    assert(length <= sizeof written_bytes);
    write_calls++;
    written_port = port;
    written_length = length;
    written_capacity = capacity;
    memcpy(written_bytes, bytes, length);
}
#define HAL_WRITE_TX_PORT(adapter, port, length, bytes, capacity) \
    observed_hif((adapter), (port), (length), (bytes), (capacity))
