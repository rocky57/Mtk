/*******************************************************************************
* Copyright (c) 2013, MediaTek Inc.
*
* This program is free software; you can redistribute it and/or modify it under
* the terms of the GNU General Public License version 2 as published by the Free
* Software Foundation.
*
* Alternatively, this software may be distributed under the terms of BSD
* license.
********************************************************************************
*/

/*******************************************************************************
* THIS SOFTWARE IS PROVIDED BY MEDIATEK "AS IS" AND ANY EXPRESS OR IMPLIED
* WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
* MERCHANTABILITY, NON-INFRINGEMENT OR FITNESS FOR A PARTICULAR PURPOSE ARE
* DISCLAIMED. IN NO EVENT SHALL MEDIATEK BE LIABLE FOR ANY DIRECT, INDIRECT,
* INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
* LIMITED TO, LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
* CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
* OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
* OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
********************************************************************************
*/

/*******************************************************************************
*                         C O M P I L E R   F L A G S
********************************************************************************
*/


/* Exact vendor HAL macros: pin and hashes in wifi-vendor-provenance.json. */
#define HAL_SET_FLAG(_M, _F)             ((_M)->u4HwFlags |= (_F))

#define HAL_TEST_FLAG(_M, _F)            ((_M)->u4HwFlags & (_F))

#define HAL_MCR_RD(_prAdapter, _u4Offset, _pu4Value) \
{ \
if (HAL_TEST_FLAG(_prAdapter, ADAPTER_FLAG_HW_ERR) == FALSE) { \
if (_prAdapter->rAcpiState == ACPI_STATE_D3) { \
ASSERT(0); \
} \
if (kalDevRegRead(_prAdapter->prGlueInfo, _u4Offset, \
_pu4Value) == FALSE) { \
HAL_SET_FLAG(_prAdapter, ADAPTER_FLAG_HW_ERR); \
fgIsBusAccessFailed = TRUE; \
DBGLOG(HAL, ERROR, \
("HAL_MCR_RD access fail! 0x%x: 0x%x \n", \
_u4Offset, *_pu4Value)); \
} \
} else { \
DBGLOG(HAL, WARN, \
("ignore HAL_MCR_RD access! 0x%x\n", _u4Offset)); \
} \
}

#define HAL_PORT_RD(_prAdapter, _u4Port, _u4Len, _pucBuf, _u4ValidBufSize) \
{ \
/*fgResult = FALSE; */ \
if (_prAdapter->rAcpiState == ACPI_STATE_D3) { \
ASSERT(0); \
} \
if (HAL_TEST_FLAG(_prAdapter, ADAPTER_FLAG_HW_ERR) == FALSE) { \
if (kalDevPortRead(_prAdapter->prGlueInfo, _u4Port, \
_u4Len, _pucBuf, \
_u4ValidBufSize) == FALSE) {	\
HAL_SET_FLAG(_prAdapter, ADAPTER_FLAG_HW_ERR); \
fgIsBusAccessFailed = TRUE; \
DBGLOG(HAL, ERROR, \
("HAL_PORT_RD access fail! 0x%x\n", \
_u4Port)); \
} \
else { \
/*fgResult = TRUE;*/ } \
} else { \
DBGLOG(HAL, WARN, \
("ignore HAL_PORT_RD access! 0x%x\n", _u4Port));	\
} \
}

#define HAL_PORT_WR(_prAdapter, _u4Port, _u4Len, _pucBuf, _u4ValidBufSize) \
{ \
/*fgResult = FALSE; */ \
if (_prAdapter->rAcpiState == ACPI_STATE_D3) { \
ASSERT(0); \
} \
if (HAL_TEST_FLAG(_prAdapter, ADAPTER_FLAG_HW_ERR) == FALSE) { \
if (kalDevPortWrite(_prAdapter->prGlueInfo, _u4Port, \
_u4Len, _pucBuf, \
_u4ValidBufSize) == FALSE) { \
HAL_SET_FLAG(_prAdapter, ADAPTER_FLAG_HW_ERR); \
fgIsBusAccessFailed = TRUE; \
DBGLOG(HAL, ERROR, \
("HAL_PORT_WR access fail! 0x%x\n", \
_u4Port)); \
} \
else { \
/*fgResult = TRUE;*/ } \
} else { \
DBGLOG(HAL, WARN, \
("ignore HAL_PORT_WR access! 0x%x\n", _u4Port));	\
} \
}

#define HAL_WRITE_TX_PORT(_prAdapter, \
_ucTxPortIdx,	\
_u4Len, \
_pucBuf, \
_u4ValidBufSize) \
{ \
ASSERT(_ucTxPortIdx < 2); \
if ((_u4ValidBufSize - _u4Len) >= sizeof(UINT_32)) { \
/* fill with single dword of zero as TX-aggregation termination */ \
*(PUINT_32)(&((_pucBuf)[ALIGN_4(_u4Len)])) = 0;	\
} \
HAL_PORT_WR(_prAdapter,	\
(_ucTxPortIdx == 0) ? MCR_WTDR0 : MCR_WTDR1, \
_u4Len, \
_pucBuf, \
_u4ValidBufSize /*temp!!*//*4KByte*/) \
}

#define HAL_READ_TX_RELEASED_COUNT(_prAdapter, aucTxReleaseCount) \
{ \
PUINT_32 pu4Value = (PUINT_32)aucTxReleaseCount; \
HAL_MCR_RD(_prAdapter, \
MCR_WTSR0, \
&pu4Value[0]); \
HAL_MCR_RD(_prAdapter, \
MCR_WTSR1, \
&pu4Value[1]); \
}
