#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""PD10: port the pinned MediaTek MT6620 STA driver to Linux 5.19.
The original MAC/MLME/RSN, firmware command/event and RX/TX implementation
is retained. Source edits are checked, not applied as blind version shims.
"""
import argparse
import re
import shutil
from pathlib import Path

REV = 'ebc1b2bf704c79438b277c673d411fc6258be6a6'
WLAN = Path('kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan')


def need(ok, msg):
    if not ok:
        raise SystemExit('MT6620 port: ' + msg)


def edit(text, old, new, n=1):
    need(text.count(old) == n, f'expected {n} occurrence(s): {old[:100]!r}, got {text.count(old)}')
    return text.replace(old, new)


def sub(text, pat, repl, n=1, flags=0):
    result, count = re.subn(pat, repl, text, flags=flags)
    need(count == n, f'expected {n} match(es): {pat[:110]!r}, got {count}')
    return result


def c_end(s, pos):
    """Find matching C brace, ignoring strings and comments."""
    depth = 0
    token = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]', re.S)
    for m in token.finditer(s, pos):
        if m.group() == '{': depth += 1
        elif m.group() == '}':
            depth -= 1
            if not depth: return m.end()
    raise SystemExit('MT6620 port: unmatched C brace')


def fn_span(s, name, occurrence=0):
    # Match definition only, not a call or forward declaration. The vendor
    # source puts the identifier at the start of a line, possibly after type.
    pat = r'(?m)^\s*(?:(?:static|inline|__init|__exit|VOID|BOOLEAN|BOOL|INT_32|INT32|UINT_32|WLAN_STATUS|PVOID|void|int|unsigned int|netdev_tx_t)\s+)*' + re.escape(name) + r'\s*\('
    matches=[]
    for m in re.finditer(pat,s):
        pos=m.end(); level=1
        while pos<len(s) and level:
            if s[pos]=='(': level+=1
            if s[pos]==')': level-=1
            pos+=1
        end=re.match(r'\s*\{',s[pos:])
        if end:
            brace=pos+end.end()-1
            matches.append((m.start(),brace,c_end(s,brace)))
    need(len(matches)>occurrence,'definition not found: '+name)
    return matches[occurrence]


def body(s,name,new):
    _,b,e=fn_span(s,name)
    return s[:b]+'{\n'+new.rstrip()+'\n}'+s[e:]


def section(s, first, last, new):
    a=s.index(first); b=s.index(last,a)
    return s[:a]+new+s[b:]


def guard_wext_private_fields(s):
    # The pinned 5.19 iw_handler_def exposes these fields only when
    # CONFIG_WEXT_PRIV is selected. They are unused by our nl80211 STA.
    old = ("\t.num_private = (__u16) sizeof(rIwPrivHandler) / sizeof(iw_handler),\n"
           "\t.num_private_args = (__u16) sizeof(rIwPrivTable) /\n"
           "\t    sizeof(struct iw_priv_args),\n")
    s = edit(s, old, "#ifdef CONFIG_WEXT_PRIV\n" + old + "#endif\n")
    old = "\t.private = rIwPrivHandler,\n\t.private_args = rIwPrivTable,\n"
    return edit(s, old, "#ifdef CONFIG_WEXT_PRIV\n" + old + "#endif\n")


def port_wakelock_os(s):
    return edit(s, '#if CONFIG_ANDROID\n#include <linux/wakelock.h>\n#endif',
                '#include "pd10-wakeup.h" /* Linux mainline PM, independent of Binder */')


def port_wakelock_kal(s):
    s = sub(s, r'#if CONFIG_ANDROID[^\n]*\ntypedef struct wake_lock KAL_WAKE_LOCK_T, \*P_KAL_WAKE_LOCK_T;\n#else\ntypedef UINT_32 KAL_WAKE_LOCK_T, \*P_KAL_WAKE_LOCK_T;\n#endif',
            '#include "pd10-wakeup.h" /* mainline wakeup source type */')
    s = sub(s, r'#if CONFIG_ANDROID[^\n]*\n#define KAL_WAKE_LOCK_INIT\(.*?\n#endif',
            '/* KAL_WAKE_LOCK_* supplied by pd10-wakeup.h. */', flags=re.S)
    return s


def port_irq_wakeup_init(s):
    # Native SDIO registration can synchronously probe and start IRQs.
    # Register first; free on register failure and after bus teardown.
    s = edit(s, '\tKAL_WAKE_LOCK_INIT(NULL, &isr_wakelock, "WLAN TIME 2");\n', '')
    s = edit(s, '\tkalInitIOBuffer();\n',
             '\tret = KAL_WAKE_LOCK_INIT(NULL, &isr_wakelock, "pd10-wlan-irq");\n\tif (ret) return ret;\n\tkalInitIOBuffer();\n')
    s = edit(s, '\tif (ret == -EIO) {\n\t\tkalUninitIOBuffer();',
             '\tif (ret == -EIO) {\n\t\tKAL_WAKE_LOCK_DESTROY(NULL, &isr_wakelock);\n\t\tkalUninitIOBuffer();')
    return s


def port_native_irq_wakeup(s):
    # Legacy WMT-HIF path had the 100 ms hold, native SDIO did not.
    # Refresh the timed wake event, only on the real non-halted IRQ path.
    start = s.index('static void mtk_sdio_interrupt(struct sdio_func *func)')
    a,b,e = fn_span(s[start:], 'mtk_sdio_interrupt')
    a += start; e += start
    t = s[a:e]
    t = edit(t, '\n\tset_bit(GLUE_FLAG_INT_BIT, &prGlueInfo->u4Flag);',
             '\n\tKAL_WAKE_LOCK_TIMEOUT(NULL, &isr_wakelock, KAL_HZ / 10);\n\tset_bit(GLUE_FLAG_INT_BIT, &prGlueInfo->u4Flag);')
    return s[:a] + t + s[e:]


def port_rx_timestamp(s):
    # net_device.last_rx was removed from mainline; RX accounting above stays.
    return edit(s, '\t\tprNetDev->last_rx = jiffies;\n', '')


# v31.2.5: all independent compiler failures from build-v31.2-unified (3).log.
# Retain the deliberately STA-only profile. Do not enable Android debug/test APIs.
def port_kernel_stddef(s):
    return edit(s, '#include <stddef.h>', '#include <linux/stddef.h>')


def port_bow_guard(s):
    old = ('\tcase NETWORK_TYPE_BOW_INDEX:\n'
           '\t\treturn prAdapter->rWifiVar.rBowFsmInfo.prTargetBssDesc;')
    new = ('\tcase NETWORK_TYPE_BOW_INDEX:\n'
           '#if CFG_ENABLE_BT_OVER_WIFI\n'
           '\t\treturn prAdapter->rWifiVar.rBowFsmInfo.prTargetBssDesc;\n'
           '#else\n\t\treturn NULL;\n#endif')
    return edit(s, old, new)


def port_sta_testmode(s):
    # Only the legacy P2P path uses the Android testmode command interface.
    # CONFIG_NL80211_TESTMODE remains disabled; cfg80211 station API stays on.
    return edit(s, '#if CONFIG_NL80211_TESTMODE\n',
                '#if CFG_ENABLE_WIFI_DIRECT && defined(CONFIG_NL80211_TESTMODE)\n')


def port_sta_testmode_header(s):
    s = port_sta_testmode(s)
    return edit(s, '#else\n#error \\\n"Please ENABLE kernel config (CONFIG_NL80211_TESTMODE) to support Wi-Fi Direct"',
                '#elif CFG_ENABLE_WIFI_DIRECT\n#error \\\n"Please ENABLE kernel config (CONFIG_NL80211_TESTMODE) to support Wi-Fi Direct"')


def port_sta_init(s):
    # RATETAB_ENT lives in the disabled P2P header. Preserve its exact
    # designated initializer values directly, without including that header.
    s = sub(s, r'RATETAB_ENT\((\d+),\s*(0x[0-9a-fA-F]+),\s*(\d+)\)',
            r'{ .bitrate = \1, .hw_value = \2, .flags = \3 }', n=12)
    s = edit(s, '#ifdef CONFIG_NL80211_TESTMODE\n\t.testmode_cmd = mtk_cfg80211_testmode_cmd,\n#endif',
             '/* PD10 STA: no Android testmode callback. */')
    return edit(s, 'PD10 MT6620: WLAN probe failed %d\\n", i4Status',
                'PD10 MT6620: WLAN probe failed %ld\\n", (long)i4Status')


def port_assoc_p2p_guard(s):
    old = ('\t{(0),\n\t p2pFuncCalculateWSC_IELenForAssocRsp,\n'
           '\t p2pFuncGenerateWSC_IEForAssocRsp}\t/* 221 */')
    # The preceding WMM entry already has a trailing comma. A C initializer
    # may end with that comma when P2P is not compiled.
    return edit(s, old, '#if CFG_ENABLE_WIFI_DIRECT\n' + old + '\n#endif')


def port_reproducible_build(s):
    # Do not suppress -Werror=date-time. No wall-clock macros in module code.
    return edit(s, '("BUILD TIME: %s %s\\n", __DATE__, __TIME__));',
                '("PD10 MT6620 source %s\\n", "' + REV + '"));')


def port_reset_guard(s):
    # The vendor WMT reset state is defined only by gl_rst.c, which is not
    # built in the mainline STA port. Do not invent a reset flag or enable
    # Android WMT just to satisfy MODPOST. Preserve the other abort reasons.
    s = edit(s, '*/ extern BOOLEAN fgIsResetting;',
             '*/\n#if CFG_CHIP_RESET_SUPPORT\nextern BOOLEAN fgIsResetting;\n#endif')
    old = ('\t\t\t   LP_OWN_BACK_TOTAL_DELAY_MS\n'
           '\t\t\t   || fgIsResetting == TRUE) {')
    new = ('\t\t\t   LP_OWN_BACK_TOTAL_DELAY_MS\n'
           '#if CFG_CHIP_RESET_SUPPORT\n'
           '\t\t\t   || READ_ONCE(fgIsResetting) == TRUE\n'
           '#endif\n\t\t\t   ) {')
    return edit(s, old, new)


def port_connect_lifecycle(s):
    """Reserve the cfg80211 connect before any command that clears key tables.

    The vendor connect callback changes infrastructure/authentication first.
    Checking PD10_IDLE only before SetSsid is too late: a concurrent/repeated
    connect could destroy an existing WPA connection and then return EBUSY.
    Every failed command releases only this attempt's CONNECTING state.
    """
    a, b, e = fn_span(s, 'mtk_cfg80211_connect')
    t = s[a:e]
    t = edit(t, 'ENUM_PARAM_AUTH_MODE_T eAuthMode;',
             'ENUM_PARAM_AUTH_MODE_T eAuthMode = AUTH_MODE_OPEN;\n\tint ret;')
    for msg in ('set auth mode error', 'set encryption mode error'):
        old = 'DBGLOG(REQ, WARN, ("' + msg + ':%lx\\n", rStatus));'
        t = edit(t, old, old + '\n\t\treturn -EIO;')
    for error in ('EINVAL', 'EFAULT', 'EIO'):
        t = t.replace('return -' + error + ';',
                      '{ ret = -' + error + '; goto connect_failed; }')
    t = edit(t, '\tASSERT(prGlueInfo);', '''\tASSERT(prGlueInfo);
    if (!sme || sme->ssid_len > 32 || (sme->ssid_len && !sme->ssid) ||
        (!sme->ssid_len && !sme->bssid) ||
        (sme->bssid && !is_valid_ether_addr(sme->bssid)) ||
        sme->crypto.n_ciphers_pairwise > 1 || sme->crypto.n_akm_suites > 1 ||
        (sme->crypto.wpa_versions && !sme->crypto.n_akm_suites)) return -EINVAL;
    if (sme->mfp == NL80211_MFP_REQUIRED ||
        (sme->crypto.wpa_versions & ~(NL80211_WPA_VERSION_1 | NL80211_WPA_VERSION_2)) ||
        (sme->auth_type != NL80211_AUTHTYPE_OPEN_SYSTEM &&
         sme->auth_type != NL80211_AUTHTYPE_SHARED_KEY &&
         sme->auth_type != NL80211_AUTHTYPE_AUTOMATIC)) return -EOPNOTSUPP;
    /* This station port has PTK/GTK commands, but no default WEP key or
     * management-key operation. Reject these before touching a live key
     * table, matching the cipher capabilities advertised by the wiphy. */
    if (sme->auth_type == NL80211_AUTHTYPE_SHARED_KEY || sme->key || sme->key_len ||
        (sme->crypto.n_ciphers_pairwise &&
         sme->crypto.ciphers_pairwise[0] != WLAN_CIPHER_SUITE_TKIP &&
         sme->crypto.ciphers_pairwise[0] != WLAN_CIPHER_SUITE_CCMP) ||
        (sme->crypto.cipher_group &&
         sme->crypto.cipher_group != WLAN_CIPHER_SUITE_TKIP &&
         sme->crypto.cipher_group != WLAN_CIPHER_SUITE_CCMP) ||
        (sme->crypto.wpa_versions && !sme->crypto.n_ciphers_pairwise) ||
        (!sme->crypto.wpa_versions && sme->privacy)) return -EOPNOTSUPP;
    if (atomic_cmpxchg(&prGlueInfo->pd10_link_state, PD10_IDLE, PD10_CONNECTING) != PD10_IDLE)
        return -EBUSY;
    prGlueInfo->pd10_local_disconnect = false;
    prGlueInfo->prAdapter->rWifiVar.rConnSettings.fgIsConnByBssidIssued = FALSE;''')
    # Vendor scan.c filters this existing BSSID constraint before evaluating
    # the SSID policy. Preserve both fields in ONE join request; SetBssid
    # alone discards the SSID, while SetSsid alone ignores a selected AP.
    t = edit(t, '\tif (sme->ssid_len > 0) {', '''\tif (sme->ssid_len > 0) {
        if (sme->bssid) {
            COPY_MAC_ADDR(prGlueInfo->prAdapter->rWifiVar.rConnSettings.aucBSSID,
                          sme->bssid);
            prGlueInfo->prAdapter->rWifiVar.rConnSettings.fgIsConnByBssidIssued = TRUE;
        }''')
    t = edit(t, '''if (sme->crypto.wpa_versions & NL80211_WPA_VERSION_1)
\t\tprGlueInfo->rWpaInfo.u4WpaVersion = IW_AUTH_WPA_VERSION_WPA;
\telse if (sme->crypto.wpa_versions & NL80211_WPA_VERSION_2)
\t\tprGlueInfo->rWpaInfo.u4WpaVersion = IW_AUTH_WPA_VERSION_WPA2;''',
             '''if (sme->crypto.wpa_versions & NL80211_WPA_VERSION_2)
\t\tprGlueInfo->rWpaInfo.u4WpaVersion = IW_AUTH_WPA_VERSION_WPA2;
\telse if (sme->crypto.wpa_versions & NL80211_WPA_VERSION_1)
\t\tprGlueInfo->rWpaInfo.u4WpaVersion = IW_AUTH_WPA_VERSION_WPA;''')
    t = t[:-1] + '''connect_failed:
    atomic_cmpxchg(&prGlueInfo->pd10_link_state, PD10_CONNECTING, PD10_IDLE);
    return ret;
}'''
    return s[:a] + t + s[e:]


def port_key_callbacks(s):
    """Keep the cfg80211 key contract and the actual STA firmware semantics.

    The vendor inferred pairwise keys from MAC addresses when adding them,
    but forgot BIT(30) when deleting them. Select PTK/GTK from cfg80211's
    explicit pairwise argument. WEP/default keys and MFP are not supported.
    """
    a, _, e = fn_span(s, 'mtk_cfg80211_add_key')
    t = s[a:e]
    t = edit(t, '\tkalMemZero(&rKey, sizeof(PARAM_KEY_T));', '''
    if (!params || !params->key || key_index > 3)
        return -EINVAL;
    if (params->cipher != WLAN_CIPHER_SUITE_TKIP &&
        params->cipher != WLAN_CIPHER_SUITE_CCMP)
        return -EOPNOTSUPP;
    if (params->key_len != (params->cipher == WLAN_CIPHER_SUITE_TKIP ? 32 : 16))
        return -EINVAL;
    if (pairwise && (key_index != 0 || !mac_addr || !is_valid_ether_addr(mac_addr)))
        return -EINVAL;
    if (!pairwise && mac_addr && !is_broadcast_ether_addr(mac_addr))
        return -EOPNOTSUPP; /* per-peer IBSS GTK is not a STA operation */
    kalMemZero(&rKey, sizeof(PARAM_KEY_T));''')
    start = t.index('\trKey.u4KeyIndex = key_index;')
    end = t.index('\n\tif (params->key) {', start)
    t = t[:start] + '''    rKey.u4KeyIndex = key_index;
    if (pairwise) {
        rKey.u4KeyIndex |= BIT(30) | BIT(31);
        COPY_MAC_ADDR(rKey.arBSSID, mac_addr);
    } else {
        eth_broadcast_addr(rKey.arBSSID);
    }
''' + t[end:]
    t = edit(t, '((UINT_32) & (((P_P2P_PARAM_KEY_T) 0)->aucKeyMaterial))',
             'offsetof(PARAM_KEY_T, aucKeyMaterial)')
    t = edit(t, 'INT_32 i4Rslt = -EINVAL;', 'INT_32 i4Rslt = -EIO;')
    s = s[:a] + t + s[e:]
    a, _, e = fn_span(s, 'mtk_cfg80211_del_key')
    t = s[a:e]
    t = edit(t, '\tkalMemZero(&rRemoveKey, sizeof(PARAM_REMOVE_KEY_T));', '''
    if (key_index > 3 ||
        (pairwise && (key_index != 0 || !mac_addr || !is_valid_ether_addr(mac_addr))))
        return -EINVAL;
    if (!pairwise && mac_addr && !is_broadcast_ether_addr(mac_addr))
        return -EOPNOTSUPP;
    kalMemZero(&rRemoveKey, sizeof(PARAM_REMOVE_KEY_T));''')
    t = edit(t, '''\tif (mac_addr)
\t\tCOPY_MAC_ADDR(rRemoveKey.arBSSID, mac_addr);
\trRemoveKey.u4KeyIndex = key_index;''', '''    if (pairwise)
        COPY_MAC_ADDR(rRemoveKey.arBSSID, mac_addr);
    else
        eth_broadcast_addr(rRemoveKey.arBSSID);
    /* Firmware removes a PTK only when IS_UNICAST_KEY (bit 30) is set. */
    rRemoveKey.u4KeyIndex = key_index | (pairwise ? BIT(30) : 0);''')
    t = edit(t, 'INT_32 i4Rslt = -EINVAL;', 'INT_32 i4Rslt = -EIO;')
    s = s[:a] + t + s[e:]
    return body(s, 'mtk_cfg80211_set_default_key', '''
    /* Required with add_key/del_key by cfg80211. The station port does not
     * advertise WEP/default-key operation; never acknowledge an operation
     * that was not submitted to firmware. PTK/GTK use add_key/del_key. */
    return -EOPNOTSUPP;''')


def port_key_capabilities(s):
    # Linux 5.19 checks this combination before allocating the wiphy. Fail
    # source preparation if a later operation-filter edit removes a callback.
    for name in ('add_key', 'del_key', 'set_default_key'):
        need(re.search(r'\.' + name + r'\s*=\s*mtk_cfg80211_' + name + r'\b', s),
             'required cfg80211 key callback missing: ' + name)
    return sub(s, r'static const UINT_32 mtk_cipher_suites\[\] = \{.*?\n\};',
               '''static const UINT_32 mtk_cipher_suites[] = {
    /* STA PTK/GTK only: WEP default keys and MFP are not implemented. */
    WLAN_CIPHER_SUITE_TKIP,
    WLAN_CIPHER_SUITE_CCMP,
};''', flags=re.S)


def port_key_log_redaction(s):
    # This vendor trace was enabled by the default DBG_CLASS_TRACE mask and
    # printed the installed PTK/GTK. Keep status/error diagnostics, not keys.
    a, b, e = fn_span(s, 'wlanoidSetAddKey')
    t = s[a:e]
    start = t.index('/* Dump PARAM_KEY content. */')
    end = t.index('\n\tif (prAdapter->rWifiVar.rConnSettings.eAuthMode', start)
    t = t[:start] + '/* PD10: never log installed encryption key material. */\n' + t[end:]
    return s[:a] + t + s[e:]


def port_tx_coalescing_buffer(s):
    # Firmware commands and the nonaggregated TX paths also use this buffer.
    # nicAllocateAdapterMemory() allocates it before nicTxInitialize(), even
    # with CFG_SDIO_TX_AGG=0; the vendor guard otherwise leaves this NULL.
    a, _, e = fn_span(s, 'nicTxInitialize')
    t = edit(s[a:e],
             '#if CFG_SDIO_TX_AGG\n'
             '\tprTxCtrl->pucTxCoalescingBufPtr = prAdapter->pucCoalescingBufCached;\n'
             '#endif /* CFG_SDIO_TX_AGG */',
             '\t/* PD10: firmware and nonaggregated TX also need this buffer. */\n'
             '\tprTxCtrl->pucTxCoalescingBufPtr = prAdapter->pucCoalescingBufCached;')
    s = s[:a] + t + s[e:]

    a, _, e = fn_span(s, 'nicTxInitCmd')
    t = s[a:e]
    t = edit(t, '\tASSERT(prAdapter);\n',
             '\tif (!prAdapter || !prCmdInfo || ucTC != TC0_INDEX)\n'
             '\t\treturn WLAN_STATUS_FAILURE;\n\n\tASSERT(prAdapter);\n')
    t = edit(t, '\tpucOutputBuf = prTxCtrl->pucTxCoalescingBufPtr;\n',
             '\tpucOutputBuf = prTxCtrl->pucTxCoalescingBufPtr;\n'
             '\tif (!pucOutputBuf || !prCmdInfo->pucInfoBuffer ||\n'
             '\t    prCmdInfo->u2InfoBufLen < sizeof(INIT_HIF_TX_HEADER_T) ||\n'
             '\t    prCmdInfo->u2InfoBufLen > HIF_TX_HDR_TX_BYTE_COUNT_MASK) {\n'
             '\t\tpr_err("PD10 MT6620: invalid firmware TX buffer\\n");\n'
             '\t\treturn WLAN_STATUS_FAILURE;\n'
             '\t}\n')
    t = edit(t, '\tprInitTxHeader->u2TxByteCount = u2OverallBufferLength;\n',
             '\t/* Check before modifying the header or copying any bytes. */\n'
             '\tif (u2OverallBufferLength > prAdapter->u4CoalescingBufCachedSize ||\n'
             '\t    u2OverallBufferLength > HIF_TX_HDR_TX_BYTE_COUNT_MASK) {\n'
             '\t\tpr_err("PD10 MT6620: firmware TX length exceeds buffer\\n");\n'
             '\t\treturn WLAN_STATUS_FAILURE;\n'
             '\t}\n\n'
             '\tprInitTxHeader->u2TxByteCount = u2OverallBufferLength;\n')
    t = edit(t, '\tASSERT(u2OverallBufferLength <= prAdapter->u4CoalescingBufCachedSize);\n',
             '\t/* Do not transmit stale bytes in the required DWORD padding. */\n'
             '\tif (u2OverallBufferLength > prCmdInfo->u2InfoBufLen)\n'
             '\t\tkalMemZero(pucOutputBuf + prCmdInfo->u2InfoBufLen,\n'
             '\t\t\t   u2OverallBufferLength - prCmdInfo->u2InfoBufLen);\n')
    return s[:a] + t + s[e:]


def port_fw_download_status(s):
    # Firmware ACKs are exactly the 4-byte init event header plus the
    # 4-byte result. The legacy consumer checked only the upper bound in
    # nicRxWaitResponse and could accept an inconsistent declared length.
    # HAL_PORT_RD records failures in fgIsBusAccessFailed, not fgResult;
    # recheck after the receive before inspecting any response fields.
    a, _, e = fn_span(s, 'wlanImageSectionDownloadStatus')
    t = edit(s[a:e],
             '\t\t} else {\n\t\t\tprInitHifRxHeader = (P_INIT_HIF_RX_HEADER_T) aucBuffer;',
             '\t\t} else if (fgIsBusAccessFailed == TRUE ||\n'
             '\t\t\t   kalIsCardRemoved(prAdapter->prGlueInfo) == TRUE ||\n'
             '\t\t\t   u4RxPktLength != sizeof(aucBuffer)) {\n'
             '\t\t\tu4Status = WLAN_STATUS_FAILURE;\n'
             '\t\t} else {\n\t\t\tprInitHifRxHeader = (P_INIT_HIF_RX_HEADER_T) aucBuffer;\n'
             '\t\t\tif (prInitHifRxHeader->rInitWifiEvent.u2RxByteCount !=\n'
             '\t\t\t    sizeof(aucBuffer)) {\n'
             '\t\t\t\tu4Status = WLAN_STATUS_FAILURE;\n'
             '\t\t\t\tbreak;\n'
             '\t\t\t}')
    return s[:a] + t + s[e:]


def port_rx_wait_response(s):
    # HAL sets fgIsBusAccessFailed on register/port errors. Its fgResult
    # assignment is commented out, so the legacy checks can report success
    # even when the receive port operation failed.
    a, _, e = fn_span(s, 'nicRxWaitResponse')
    t = edit(s[a:e], '\tDEBUGFUNC("nicRxWaitResponse");\n',
             '\tDEBUGFUNC("nicRxWaitResponse");\n'
             '\tif (!prAdapter || !pucRspBuffer || !pu4Length ||\n'
             '\t    ucPortIdx >= 2 || !u4MaxRespBufferLen)\n'
             '\t\treturn WLAN_STATUS_FAILURE;\n'
             '\t*pu4Length = 0;\n'
             '\tif (fgIsBusAccessFailed == TRUE ||\n'
             '\t    kalIsCardRemoved(prAdapter->prGlueInfo) == TRUE)\n'
             '\t\treturn WLAN_STATUS_FAILURE;\n')
    t = sub(t, r'if \(!fgResult\)',
            'if (!fgResult || fgIsBusAccessFailed == TRUE ||\n'
            '\t\t    kalIsCardRemoved(prAdapter->prGlueInfo) == TRUE)', 2)
    return s[:a] + t + s[e:]


class Port:
    def __init__(self, path): self.path=path; self.changed=[]
    def read(self, name): return (self.path/name).read_text(encoding='utf-8',errors='surrogateescape')
    def write(self, name, s):
        (self.path/name).write_text(s,encoding='utf-8',errors='surrogateescape');self.changed.append(name)
    def mod(self,name,func): self.write(name,func(self.read(name)))

    def config(self):
        s=self.read('include/config.h')
        # The original PC Linux branch already supplies native Linux SDIO.
        # Do not fake CONFIG_X86 on ARM and never bind the BT/FM SDIO function.
        for name in ('MTK_WCN_HIF_SDIO','CFG_CHIP_RESET_SUPPORT','CFG_ENABLE_BT_OVER_WIFI','CFG_ENABLE_WIFI_DIRECT','CFG_BOW_TEST','CFG_SUPPORT_802_11W','CFG_SDIO_INTR_ENHANCE','CFG_SDIO_RX_ENHANCE','CFG_SDIO_RX_AGG','CFG_SDIO_TX_AGG'):
            s,n=re.subn(r'(?m)^(#define\s+'+name+r'\s+)\d+([^\n]*)$',r'\g<1>0\2',s);need(n>0,name)
        # Leave CFG_ENABLE_FW_DOWNLOAD, ACK, encryption, NVRAM and the
        # chipset-specific firmware protocol intact. Disable optional Android
        # power-save during initial bring-up: firmware power control remains.
        s=sub(s,r'(?m)^(#define\s+CFG_INIT_POWER_SAVE_PROF\s+)ENUM_PSP_FAST_SWITCH',r'\g<1>ENUM_PSP_CONTINUOUS_ACTIVE')
        self.write('include/config.h',s)
        s=self.read('Makefile')
        s=edit(s,'obj-$(CONFIG_MTK_COMBO_WIFI) += $(MODULE_NAME).o','obj-m += $(MODULE_NAME).o')
        # Android WMT reset and P2P/BOW are not STA dependencies. Do not
        # compile their legacy cfg80211 or generic-netlink glue.
        s=edit(s,'$(COMMON_DIR)wlan_oid.o \\\n\t       \t\t$(COMMON_DIR)wlan_bow.o','$(COMMON_DIR)wlan_oid.o')
        s=edit(s,'\t\t\t$(OS_DIR)gl_bow.o \\\n','')
        s=edit(s,'\t\t\t$(OS_DIR)gl_rst.o \\\n','')
        s=section(s,'COMMON_OBJS += $(COMMON_DIR)wlan_p2p.o','ifeq ($(MTK_WAPI_SUPPORT), yes)','# PD10 station-only: omit Android P2P objects.\n\n')
        s=edit(s,'ccflags-y += -DLINUX -DMT6620','ccflags-y += -DLINUX -DMT6620 -include $(src)/os/linux/include/pd10-compat.h\nccflags-y += -Wno-error=format -Wno-error=unused-function -Wno-error=unused-variable -Wno-error=unused-but-set-variable -Wno-error=misleading-indentation')
        self.write('Makefile',s)

    def os_header(self):
        s=self.read('os/linux/include/gl_os.h')
        s=edit(s,'struct firmware *prFw;','const struct firmware *prFw;\n\tatomic_t pd10_link_state;\n\tbool pd10_local_disconnect;\n\tbool pd10_irq_claimed;\n\tconst struct firmware *pd10_nvram;\n\tbool pd10_nvram_checked;')
        self.write('os/linux/include/gl_os.h',s)
        self.mod('os/linux/include/gl_kal.h',lambda s:edit(s,'VOID kalTimeoutHandler(unsigned long arg);','VOID kalTimeoutHandler(struct timer_list *timer);'))

    def sdio(self):
        s=self.read('os/linux/hif/sdio/sdio.c')
        s=sub(s,r'(?m)^\s*\{SDIO_DEVICE\(0x037a, 0x020[b-c]\)\},[^\n]*\n','\n',2)
        s=edit(s,'static unsigned int in_interrupt = 0;','/* SDIO host is claimed explicitly outside the SDIO IRQ callback. */')
        # Existing callback uses direct sdio_writel; all other accesses are
        # from task context. Linux's SDIO core handles recursive claim.
        s=sub(s,r'if \(!in_interrupt\) \{\s*(sdio_(?:claim|release)_host\([^;]+\);)\s*\}',r'\1',10)
        s=edit(s,'\tASSERT(func);\n\tASSERT(id);','\tASSERT(func);\n\tASSERT(id);\n\tif (func->num != 1 || func->vendor != 0x037a || func->device != 0x020a)\n\t\treturn -ENODEV;')
        # Initialize hardware exactly once; a failed probe must not leave the
        # function enabled or call the success-only legacy wlanRemove path.
        s=edit(s,'\t\tpfWlanRemove();\n\t\tret = -1;','\t\tsdio_claim_host(func);\n\t\tsdio_disable_func(func);\n\t\tsdio_release_host(func);\n\t\tret = -EIO;')
        # On 5.19 driver PM is dev_pm_ops; old no-op suspend/resume callbacks
        # provide no functionality and must not be assigned to device_driver.
        s=edit(s,'\tmtk_sdio_driver.drv.suspend = mtk_sdio_suspend;\n\tmtk_sdio_driver.drv.resume = mtk_sdio_resume;','\t/* No system-suspend support for the PD10 experimental STA port. */')
        s=edit(s,'\tpfRemove();\n\n#if MTK_WCN_HIF_SDIO','\n#if MTK_WCN_HIF_SDIO')
        s=edit(s,'\tpfWlanRemove();\n\n\tsdio_claim_host(func);','\tpfWlanRemove();\n\tsdio_set_drvdata(func, NULL);\n\n\tsdio_claim_host(func);')
        # Keep the 256-byte block size that the board ROM/HIF path uses.
        s=edit(s,'ret = sdio_set_block_size(func, 512);','ret = sdio_set_block_size(func, 256);')
        s=edit(s,'if (ret) {\n/* printk(KERN_INFO DRV_NAME"sdio_set_block_size 512 failed!\\n"); */\n\t} else {','if (ret) {\n\t\tdev_err(&func->dev, "PD10 SDIO block size failed: %d\\n", ret);\n\t\treturn FALSE;\n\t} else {')
        # Buffer length rounded to SDIO block boundary: check actual capacity,
        # use bounce buffer for padding rather than over-reading/writing it.
        s=body(s,'kalDevPortRead','''    struct sdio_func *f = prGlueInfo->rHifInfo.func;
    unsigned int wire;
    u8 *bounce = NULL;
    int ret;
    if (!f || !pucBuf || !u2Len || u2Len > u2ValidOutBufSize || !f->cur_blksize)
        return FALSE;
    wire = u2Len >= f->cur_blksize ? roundup((unsigned int)u2Len, f->cur_blksize) : u2Len;
    if (wire > 16384) return FALSE;
    bounce = kmalloc(wire, GFP_KERNEL);
    if (!bounce) return FALSE;
    sdio_claim_host(f);
    ret = sdio_readsb(f, bounce ? bounce : pucBuf, u2Port, wire);
    sdio_release_host(f);
    if (!ret && bounce) memcpy(pucBuf, bounce, u2Len);
    kfree(bounce);
    if (ret) dev_err_ratelimited(&f->dev, "PD10 RX port %x len %u err %d\\n", u2Port, wire, ret);
    return ret == 0;''')
        s=body(s,'kalDevPortWrite','''    struct sdio_func *f = prGlueInfo->rHifInfo.func;
    unsigned int wire;
    u8 *bounce = NULL;
    int ret;
    if (!f || !pucBuf || !u2Len || u2Len > u2ValidInBufSize || !f->cur_blksize)
        return FALSE;
    wire = u2Len >= f->cur_blksize ? roundup((unsigned int)u2Len, f->cur_blksize) : u2Len;
    if (wire > 16384) return FALSE;
    bounce = kzalloc(wire, GFP_KERNEL);
    if (!bounce) return FALSE;
    memcpy(bounce, pucBuf, u2Len);
    sdio_claim_host(f);
    ret = sdio_writesb(f, u2Port, bounce ? bounce : pucBuf, wire);
    sdio_release_host(f);
    kfree(bounce);
    if (ret) dev_err_ratelimited(&f->dev, "PD10 TX port %x len %u err %d\\n", u2Port, wire, ret);
    return ret == 0;''')
        # Native SDIO irq is a real Linux IRQ callback, not a fake event.
        s=edit(s,'ret = sdio_claim_irq(prHifInfo->func, mtk_sdio_interrupt);','ret = sdio_claim_irq(prHifInfo->func, mtk_sdio_interrupt);\n\tif (!ret) prGlueInfo->pd10_irq_claimed = true;')
        s=edit(s,'ret = sdio_release_irq(prHifInfo->func);','if (prGlueInfo->pd10_irq_claimed) {\n\t\tret = sdio_release_irq(prHifInfo->func);\n\t\tprGlueInfo->pd10_irq_claimed = false;\n\t}')
        self.write('os/linux/hif/sdio/sdio.c',s)

    def kal(self):
        s=self.read('os/linux/gl_kal.c')
        first=s.index('#if CFG_ENABLE_FW_DOWNLOAD\n\nstatic struct file *filp')
        _,_,end=fn_span(s,'kalFirmwareImageUnmapping',1)
        end+=re.match(r'\s*#endif',s[end:]).end()
        # Firmware ROM protocol remains in wlan_lib.c. No addr_limit/cred
        # manipulation; select one of the two recovered original PD10 blobs.
        s=s[:first]+'''#if CFG_ENABLE_FW_DOWNLOAD
#include <linux/moduleparam.h>
/* Zero is the legacy unverified normal-image path. UART WMT startup
 * supplies the exact hardware revision before registering this driver. */
static unsigned int pd10_wmt_rev;
module_param(pd10_wmt_rev, uint, 0400);
MODULE_PARM_DESC(pd10_wmt_rev, "WMT-reported hardware revision (0, 0x8a10, 0x8a11 or 0x8a30)");
PVOID kalFirmwareImageMapping(IN P_GLUE_INFO_T g, OUT PPVOID buf,
                              OUT PUINT_32 size)
{
    int ret;
    bool e6 = pd10_wmt_rev == 0x8a30;
    const char *name = e6 ? "WIFI_RAM_CODE_E6" : "WIFI_RAM_CODE";
    *buf = NULL; *size = 0; g->prFw = NULL;
    if (pd10_wmt_rev != 0 && pd10_wmt_rev != 0x8a10 && pd10_wmt_rev != 0x8a11 && !e6) return NULL;
    ret = request_firmware(&g->prFw, name, &g->rHifInfo.func->dev);
    if (ret) { dev_err(&g->rHifInfo.func->dev, "PD10 firmware request %d\\n", ret); return NULL; }
    if (g->prFw->size != (e6 ? 158288 : 159280)) {
        dev_err(&g->rHifInfo.func->dev, "PD10 invalid firmware size %zu\\n", g->prFw->size);
        release_firmware(g->prFw); g->prFw = NULL; return NULL;
    }
    *size = g->prFw->size;
    *buf = (void *)g->prFw->data;
    return *buf;
}
VOID kalFirmwareImageUnmapping(IN P_GLUE_INFO_T g, IN PVOID handle, IN PVOID buf)
{
    if (g->prFw) release_firmware(g->prFw);
    g->prFw = NULL;
}
#endif
'''+s[end:]
        s=edit(s,'memcpy(prGlueInfo->prDevHandler->dev_addr,\n\t\t       pucMacAddr, PARAM_MAC_ADDR_LEN);','eth_hw_addr_set(prGlueInfo->prDevHandler, pucMacAddr);')
        s=sub(s,r'netif_rx_ni\(prSkb\);','netif_rx(prSkb);')
        s=edit(s,'skb->tail = (unsigned char *)((UINT_32) (pucPacketStart + u4PacketLen));','skb_set_tail_pointer(skb, u4PacketLen);')
        s=edit(s,'\tinit_timer(&(prGlueInfo->tickfn));\n\tprGlueInfo->tickfn.function = prTimerHandler;\n\tprGlueInfo->tickfn.data = (unsigned long)prGlueInfo;','\ttimer_setup(&prGlueInfo->tickfn, kalTimeoutHandler, 0);')
        s=edit(s,'VOID kalTimeoutHandler(unsigned long arg)\n{\n\tP_GLUE_INFO_T prGlueInfo = (P_GLUE_INFO_T) arg;','VOID kalTimeoutHandler(struct timer_list *timer)\n{\n\tP_GLUE_INFO_T prGlueInfo = from_timer(prGlueInfo, timer, tickfn);')
        s=edit(s,'\tdel_timer_sync(&(prGlueInfo->tickfn));\n\n\tprGlueInfo->tickfn.expires = jiffies + u4Interval * HZ / MSEC_PER_SEC;\n\tadd_timer(&(prGlueInfo->tickfn));','\tmod_timer(&prGlueInfo->tickfn, jiffies + msecs_to_jiffies(u4Interval));')
        # Preserve file helper API but never use set_fs or user credentials.
        s=body(s,'kalFileRead','''    loff_t pos = offset;
    return kernel_read(file, data, size, &pos);''')
        s=body(s,'kalFileWrite','''    loff_t pos = offset;
    return kernel_write(file, data, size, &pos);''')
        s=edit(s,'\tmm_segment_t oldfs;\n\tint err = 0;\n\n\toldfs = get_fs();\n\tset_fs(get_ds());\n\tfilp = filp_open(path, flags, rights);\n\tset_fs(oldfs);','\tint err = 0;\n\tfilp = filp_open(path, flags, rights);')
        s=edit(s,'wlanCheckSystemConfiguration(prGlueInfo->prAdapter);','/* Do not synthesize NVRAM-warning SSIDs. Real RF results only. */\n\tif (!prGlueInfo->fgNvramAvailable) pr_warn_once("PD10 MT6620: no stock WLAN NVRAM; board calibration unavailable\\n");')
        s=edit(s,'cfg80211_scan_done(prScanRequest, FALSE);','pd10_scan_done(prScanRequest, false);')
        s=edit(s,'cfg80211_put_bss(bss);','cfg80211_put_bss(wiphy, bss);')
        # cfg80211 5.19 does not expose SME state to drivers. Track the
        # actual submitted connect/disconnect and deliver exactly one event.
        a=s.index('/* CFG80211 Indication */'); b=s.index('\n\t\t}\n\t\tbreak;',a)
        s=s[:a]+'''/* PD10 cfg80211 association/roam notification */
            {
                int old = atomic_read(&prGlueInfo->pd10_link_state);
                if (old == PD10_CONNECTING && atomic_cmpxchg(&prGlueInfo->pd10_link_state, PD10_CONNECTING, PD10_CONNECTED) == PD10_CONNECTING) {
                    cfg80211_connect_result(prGlueInfo->prDevHandler, arBssid,
                        prGlueInfo->aucReqIe, prGlueInfo->u4ReqIeLength,
                        prGlueInfo->aucRspIe, prGlueInfo->u4RspIeLength,
                        WLAN_STATUS_SUCCESS, GFP_KERNEL);
                } else if (old == PD10_CONNECTED && eStatus == WLAN_STATUS_ROAM_OUT_FIND_BEST) {
                    struct cfg80211_roam_info info = {
                        .channel = prChannel, .bssid = arBssid,
                        .req_ie = prGlueInfo->aucReqIe, .req_ie_len = prGlueInfo->u4ReqIeLength,
                        .resp_ie = prGlueInfo->aucRspIe, .resp_ie_len = prGlueInfo->u4RspIeLength,
                    };
                    cfg80211_roamed(prGlueInfo->prDevHandler, &info, GFP_KERNEL);
                }
                if (bss) cfg80211_put_bss(priv_to_wiphy(prGlueInfo), bss);
            }'''+s[b:]
        s=sub(s,r'WLAN_CAPABILITY_ESS,\s*WLAN_CAPABILITY_ESS\);','IEEE80211_BSS_TYPE_ESS, IEEE80211_PRIVACY_ANY);')
        s=sub(s,r'(cfg80211_inform_bss\(priv_to_wiphy\s*\(prGlueInfo\),\s*prChannel,\s*)arBssid,',r'\1CFG80211_BSS_FTYPE_UNKNOWN, arBssid,')
        a=s.index('\t\tif (prGlueInfo->fgIsRegistered == TRUE\n\t\t    && prGlueInfo->prDevHandler->ieee80211_ptr->sme_state');b=s.index('\n\n\t\tprGlueInfo->eParamMediaStateIndicated',a)
        s=s[:a]+'''        if (prGlueInfo->fgIsRegistered == TRUE) {
            int old = atomic_xchg(&prGlueInfo->pd10_link_state, PD10_IDLE);
            if (old == PD10_CONNECTED)
                cfg80211_disconnected(prGlueInfo->prDevHandler, 0, NULL, 0,
                                     prGlueInfo->pd10_local_disconnect, GFP_KERNEL);
            else if (old == PD10_CONNECTING)
                cfg80211_connect_result(prGlueInfo->prDevHandler, NULL, NULL, 0, NULL, 0,
                                       WLAN_STATUS_UNSPECIFIED_FAILURE, GFP_KERNEL);
            prGlueInfo->pd10_local_disconnect = false;
        }'''+s[b:]
        a=s.index('\t\tif (prGlueInfo->prDevHandler->ieee80211_ptr->sme_state',s.index('case WLAN_STATUS_CONNECT_INDICATION:'));b=s.index('\n\t\tbreak;',a)
        s=s[:a]+'''        if (atomic_cmpxchg(&prGlueInfo->pd10_link_state, PD10_CONNECTING, PD10_IDLE) == PD10_CONNECTING)
            cfg80211_connect_result(prGlueInfo->prDevHandler, NULL,
                prGlueInfo->aucReqIe, prGlueInfo->u4ReqIeLength,
                prGlueInfo->aucRspIe, prGlueInfo->u4RspIeLength,
                WLAN_STATUS_UNSPECIFIED_FAILURE, GFP_KERNEL);'''+s[b:]
        self.write('os/linux/gl_kal.c',s)

    def cfg80211(self):
        for f in ('os/linux/gl_cfg80211.c','os/linux/include/gl_cfg80211.h'):
            s=self.read(f)
            s=sub(s,r'enum nl80211_iftype type,\s*u32 \* flags, struct vif_params \*params','enum nl80211_iftype type, struct vif_params *params')
            s=sub(s,r'u8 \* mac, struct station_info \*sinfo','const u8 *mac, struct station_info *sinfo')
            s=sub(s,r'(mtk_cfg80211_scan\(struct wiphy \*wiphy,\s*)struct net_device \*ndev,\s*',r'\1')
            s=edit(s,'struct net_device *ndev,\n\t\t\t       struct ieee80211_channel *chan,\n\t\t\t       enum nl80211_channel_type channel_type,','struct wireless_dev *wdev,\n\t\t\t       struct ieee80211_channel *chan,')
            s=sub(s,r'(mtk_cfg80211_cancel_remain_on_channel\(struct wiphy \*wiphy,\s*)struct net_device \*ndev',r'\1struct wireless_dev *wdev')
            s=sub(s,r'mtk_cfg80211_mgmt_tx\(struct wiphy \*wiphy,\s*struct net_device \*ndev,\s*struct ieee80211_channel \*channel,\s*bool offscan,\s*enum nl80211_channel_type channel_type,\s*bool channel_type_valid,\s*unsigned int wait,\s*const u8 \* buf,\s*size_t len,\s*bool no_cck, bool dont_wait_for_ack, u64 \* cookie\)','mtk_cfg80211_mgmt_tx(struct wiphy *wiphy, struct wireless_dev *wdev, struct cfg80211_mgmt_tx_params *params, u64 *cookie)')
            s=sub(s,r'(mtk_cfg80211_mgmt_tx_cancel_wait\(struct wiphy \*wiphy,\s*)struct net_device \*ndev',r'\1struct wireless_dev *wdev')
            if f.endswith('.c'):
                for name in ('TX_BITRATE','SIGNAL','TX_PACKETS','TX_FAILED'):
                    s=s.replace('STATION_INFO_'+name,'BIT_ULL(NL80211_STA_INFO_'+name+')')
                s=edit(s,'sinfo->rx_packets = prGlueInfo->rNetDevStats.rx_packets;','sinfo->rx_packets = prGlueInfo->rNetDevStats.rx_packets;\n\tsinfo->filled |= BIT_ULL(NL80211_STA_INFO_RX_PACKETS);')
                s=s.replace('params->channel','params->chandef.chan')
                s=edit(s,'sizeof(MAC_ADDR_LEN),','MAC_ADDR_LEN,')
                s=edit(s,'kalMemSet(prWepKey, 0, sizeof(prWepKey));','kalMemSet(prWepKey, 0, sizeof(wepBuf));')
                # Set scan request BEFORE submission: immediate completion
                # must not race publication. Use the same spinlock as RX.
                a,b,e=fn_span(s,'mtk_cfg80211_scan');t=s[a:e]
                t=edit(t,'\tPARAM_SCAN_REQUEST_EXT_T rScanRequest;','\tPARAM_SCAN_REQUEST_EXT_T rScanRequest;\n\tGLUE_SPIN_LOCK_DECLARATION();')
                t=edit(t,'\tif (prGlueInfo->prScanRequest != NULL) {\n\t\treturn -EBUSY;\n\t}','')
                t=edit(t,'\trStatus = kalIoctl(prGlueInfo,','\tGLUE_ACQUIRE_SPIN_LOCK(prGlueInfo, SPIN_LOCK_NET_DEV);\n\tif (prGlueInfo->prScanRequest) { GLUE_RELEASE_SPIN_LOCK(prGlueInfo, SPIN_LOCK_NET_DEV); return -EBUSY; }\n\tprGlueInfo->prScanRequest = request;\n\tGLUE_RELEASE_SPIN_LOCK(prGlueInfo, SPIN_LOCK_NET_DEV);\n\trStatus = kalIoctl(prGlueInfo,')
                t=edit(t,'\t\treturn -EINVAL;\n\t}\n\n\tprGlueInfo->prScanRequest = request;','\t\tGLUE_ACQUIRE_SPIN_LOCK(prGlueInfo, SPIN_LOCK_NET_DEV);\n\t\tif (prGlueInfo->prScanRequest == request) prGlueInfo->prScanRequest = NULL;\n\t\telse { GLUE_RELEASE_SPIN_LOCK(prGlueInfo, SPIN_LOCK_NET_DEV); return 0; }\n\t\tGLUE_RELEASE_SPIN_LOCK(prGlueInfo, SPIN_LOCK_NET_DEV);\n\t\treturn -EIO;\n\t}')
                s=s[:a]+t+s[e:]
                a,b,e=fn_span(s,'mtk_cfg80211_disconnect');t=s[a:e]
                t=edit(t,'\trStatus = kalIoctl(prGlueInfo,','\tprGlueInfo->pd10_local_disconnect = true;\n\trStatus = kalIoctl(prGlueInfo,')
                t=edit(t,'\t\treturn -EFAULT;','\t\tprGlueInfo->pd10_local_disconnect = false;\n\t\treturn -EFAULT;')
                s=s[:a]+t+s[e:]
                # Non-station operation is not advertised, and no success is
                # returned for the original unimplemented operations.
                s=body(s,'mtk_cfg80211_change_iface','''    if (type != NL80211_IFTYPE_STATION) return -EOPNOTSUPP;
    ndev->ieee80211_ptr->iftype = type;
    return 0;''')
                s=body(s,'mtk_cfg80211_join_ibss','    return -EOPNOTSUPP;')
                s=body(s,'mtk_cfg80211_leave_ibss','    return -EOPNOTSUPP;')
            self.write(f,s)

    def init(self):
        s=self.read('os/linux/gl_init.c')
        s=edit(s,'MODULE_SUPPORTED_DEVICE(NIC_NAME);','MODULE_FIRMWARE("WIFI_RAM_CODE");\nMODULE_FIRMWARE("WIFI_RAM_CODE_E6");\nMODULE_FIRMWARE("pd10-wifi-nvram.bin");')
        s=edit(s,'static UINT_16 wlanSelectQueue(struct net_device *dev, struct sk_buff *skb)','static UINT_16 wlanSelectQueue(struct net_device *dev, struct sk_buff *skb, struct net_device *sb_dev)')
        s=edit(s,'int wlanHardStartXmit(struct sk_buff *prSkb, struct net_device *prDev)','netdev_tx_t wlanHardStartXmit(struct sk_buff *prSkb, struct net_device *prDev)')
        s=edit(s,'cfg80211_scan_done(prScanRequest, TRUE);','pd10_scan_done(prScanRequest, true);')
        s=edit(s,'flush_delayed_work_sync(&workq);','cancel_delayed_work_sync(&workq);')
        s=edit(s,'wait_for_completion_interruptible(&prGlueInfo->rHaltComp);','wait_for_completion(&prGlueInfo->rHaltComp);')
        s=edit(s,'kalCancelTimer(prGlueInfo);\n\n\tglClearHifInfo','kalCancelTimer(prGlueInfo);\n\tif (prGlueInfo->pd10_nvram) release_firmware(prGlueInfo->pd10_nvram);\n\n\tglClearHifInfo')
        s=edit(s,'prDev = ((struct sdio_func *)pvData)->dev;','prDev = &((struct sdio_func *)pvData)->dev;')
        s=edit(s,'NIC_INF_NAME,\n\t\t\t\t\t\t   ether_setup,','NIC_INF_NAME, NET_NAME_UNKNOWN,\n\t\t\t\t\t\t   ether_setup,')
        s=edit(s,'BIT(NL80211_IFTYPE_STATION) | BIT(NL80211_IFTYPE_ADHOC);','BIT(NL80211_IFTYPE_STATION);')
        s=edit(s,'\tprWdev->wiphy->bands[IEEE80211_BAND_5GHZ] = &mtk_band_5ghz;','\tprWdev->wiphy->bands[IEEE80211_BAND_5GHZ] = NULL;')
        s=sub(s,r'#if LINUX_VERSION_CODE >= KERNEL_VERSION\(3, 2, 0\)\s*prWdev->wiphy->flags = WIPHY_FLAG_CUSTOM_REGULATORY \|\s*WIPHY_FLAG_SUPPORTS_FW_ROAM;\s*#else\s*prWdev->wiphy->flags = WIPHY_FLAG_CUSTOM_REGULATORY;\s*#endif','\tprWdev->wiphy->flags = WIPHY_FLAG_SUPPORTS_FW_ROAM;\n\t/* Regulatory core stays enabled; no custom-regulatory bypass. */')
        s=sub(s,r'(?m)^\s*\.(?:join_ibss|leave_ibss|remain_on_channel|cancel_remain_on_channel|mgmt_tx|mgmt_tx_cancel_wait|get_key|set_pmksa|del_pmksa|flush_pmksa)\s*=\s*mtk_cfg80211_\w+,\n','\n',10)
        s=edit(s,'\t.ndo_do_ioctl = wlanDoIOCTL,\n','\t/* Android private IOCTL access is not exposed. */\n')
        # Do not expose the vendor private WEXT commands, but retain wireless
        # events used by the original MAC glue. nl80211 is the STA API.
        s=sub(s,r'#ifdef CONFIG_WIRELESS_EXT\s*prGlueInfo->prDevHandler->wireless_handlers = &wext_handler_def;\s*#endif','/* nl80211 only; no vendor private ioctl handlers. */')
        s=edit(s,'\tprWdev->wiphy->wext = &wext_handler_def;','\t/* Use the native cfg80211 operations, not Android private WEXT. */')
        s=edit(s,'\tprGlueInfo->prScanRequest = NULL;\n\n\tinit_completion','\tprGlueInfo->prScanRequest = NULL;\n\tatomic_set(&prGlueInfo->pd10_link_state, PD10_IDLE);\n\n\tinit_completion')
        # Android early suspend is not present in the target kernel. Remove
        # the complete block, not just its obsolete IPv6 in_device casts.
        s=section(s,'#ifndef CONFIG_X86\nUINT_8 g_aucBufIpAddr','extern void wlanRegisterNotifier(void);','/* Android early-suspend code omitted on mainline PD10. */\n\n')
        s=edit(s,'\t\t\ti4DevIdx = -1;\n\t\t}\n\n\t\tif (register_netdev','\t\t\ti4DevIdx = -1;\n\t\t\tbreak;\n\t\t}\n\n\t\tif (register_netdev')
        s=edit(s,'\tif (NULL != prGlueInfo->prDevHandler) {','\tif (prGlueInfo && NULL != prGlueInfo->prDevHandler) {')
        s=edit(s,'memcpy(prGlueInfo->prDevHandler->dev_addr,\n\t\t\t\t       &MacAddr.sa_data, ETH_ALEN);','eth_hw_addr_set(prGlueInfo->prDevHandler, (u8 *)MacAddr.sa_data);')
        # Actual permanent MAC is needed; never register a broken interface.
        s=edit(s,'if (rStatus != WLAN_STATUS_SUCCESS) {\n\t\t\t\tDBGLOG(INIT, WARN,\n\t\t\t\t       ("set MAC addr fail 0x%lx\\n", rStatus));\n\t\t\t\tprGlueInfo->u4ReadyFlag = 0;','if (rStatus != WLAN_STATUS_SUCCESS || !is_valid_ether_addr((u8 *)MacAddr.sa_data)) {\n\t\t\t\tpr_err("PD10 MT6620: invalid firmware/NVRAM MAC\\n");\n\t\t\t\tprGlueInfo->u4ReadyFlag = 0;\n\t\t\t\ti4Status = -EIO;\n\t\t\t\tbreak;')
        s=edit(s,'\t\tif (TRUE == prAdapter->fgEnable5GBand)\n\t\t\tprWdev->wiphy->bands[IEEE80211_BAND_5GHZ] =\n\t\t\t    &mtk_band_5ghz;','\t\t/* PD10 first port uses 2.4 GHz only. */')
        # Probe failure must clean up even before wlanNetRegister assigned
        # the global device index. Track actual stages, never free live IRQs.
        a,b,e=fn_span(s,'wlanProbe');t=s[a:e]
        t=edit(t,'\tBOOL bRet = FALSE;','\tBOOL bRet = FALSE;\n\tbool started = false;')
        t=edit(t,'\t\t\tif (i4Status < 0) {\n\t\t\t\tbreak;\n\t\t\t}','\t\t\tif (i4Status < 0) {\n\t\t\t\tbreak;\n\t\t\t}\n\t\t\tstarted = true;')
        t=edit(t,'\t\t\t\t\t\t      "tx_thread");','\t\t\t\t\t\t      "tx_thread");\n\t\tif (IS_ERR(prGlueInfo->main_thread)) { i4Status = PTR_ERR(prGlueInfo->main_thread); prGlueInfo->main_thread = NULL; break; }')
        t=edit(t,'\t\t\tprRegInfo->u4PowerMode = CFG_INIT_POWER_SAVE_PROF;','\t\t\tprRegInfo->u4PowerMode = CFG_INIT_POWER_SAVE_PROF;\n\t\t\tif (!prGlueInfo->fgNvramAvailable) pr_warn("PD10 MT6620: stock NVRAM unavailable; firmware calibration only\\n");')
        t=edit(t,'\treturn i4Status;','''    if (i4Status && prWdev) {
        if (prGlueInfo) {
            if (prGlueInfo->pd10_irq_claimed) glBusFreeIrq(prWdev->netdev, prGlueInfo);
            if (prGlueInfo->main_thread) {
                prGlueInfo->u4Flag |= GLUE_FLAG_HALT;
                wake_up_interruptible(&prGlueInfo->waitq);
                wait_for_completion(&prGlueInfo->rHaltComp);
                prGlueInfo->main_thread = NULL;
            }
            if (started) wlanAdapterStop(prAdapter);
            if (prGlueInfo->fgIsRegistered) wlanNetUnregister(prWdev);
        }
        if (prGlueInfo) sdio_set_drvdata(prGlueInfo->rHifInfo.func, NULL);
        wlanNetDestroy(prWdev);
        gPrDev = NULL;
    }
    if (i4Status) pr_err("PD10 MT6620: WLAN probe failed %d\\n", i4Status);
    else pr_info("PD10 MT6620: real WLAN netdev registered\\n");
    return i4Status;''')
        s=s[:a]+t+s[e:]
        self.write('os/linux/gl_init.c',s)
        # Match the net_device_ops TX return type at any declaration.
        for path in self.path.rglob('*.h'):
            t=path.read_text(encoding='utf-8',errors='surrogateescape');new=re.sub(r'\bint\s+(wlanHardStartXmit\s*\()',r'netdev_tx_t \1',t)
            if new!=t:self.write(str(path.relative_to(self.path)),new)

    def platform(self):
        s=self.read('os/linux/platform.c')
        # Old notifier was exclusively for Android early suspend; do not
        # touch IPv4/IPv6 address lists from a legacy notifier callback.
        s=section(s,'static int netdev_event(','#ifndef CONFIG_X86\n#if defined(CONFIG_HAS_EARLYSUSPEND)\n\n/*','''/* Linux owns IP addresses/ARP while the station is running. */
void wlanRegisterNotifier(void) { }
void wlanUnregisterNotifier(void) { }

''')
        # Replace the obsolete private file helpers and use the exact
        # board NVRAM as a cached read-only firmware blob, if available.
        for name in ('nvram_read','nvram_write'):
            a,_,e=fn_span(s,name)
            s=s[:a]+'\n/* PD10: legacy NVRAM file helper removed. */'+s[e:]
        s=body(s,'kalCfgDataRead16','''    const struct firmware *fw;
    int ret;
    if (!pu2Data || !prGlueInfo->rHifInfo.func) return FALSE;
    if (!prGlueInfo->pd10_nvram_checked) {
        prGlueInfo->pd10_nvram_checked = true;
        ret = request_firmware_direct(&fw, "pd10-wifi-nvram.bin", &prGlueInfo->rHifInfo.func->dev);
        if (!ret) {
            if (fw->size == sizeof(WIFI_CFG_PARAM_STRUCT))
                prGlueInfo->pd10_nvram = fw;
            else {
                dev_warn(&prGlueInfo->rHifInfo.func->dev, "PD10 wrong stock NVRAM size %zu, expected %zu\\n", fw->size, sizeof(WIFI_CFG_PARAM_STRUCT));
                release_firmware(fw);
            }
        }
    }
    fw = prGlueInfo->pd10_nvram;
    if (!fw || u4Offset > fw->size || sizeof(*pu2Data) > fw->size - u4Offset) return FALSE;
    memcpy(pu2Data, fw->data + u4Offset, sizeof(*pu2Data));
    return TRUE;''')
        s=body(s,'kalCfgDataWrite16','    /* Board calibration is immutable in TabletOS. */\n    return FALSE;')
        self.write('os/linux/platform.c',s)

    def core(self):
        # The driver may not emit synthetic scan entries, and must not push
        # zeros as calibration when a recovered board blob is absent.
        s=self.read('common/wlan_lib.c')
        s=edit(s,'\t\twlanLoadManufactureData(prAdapter, prRegInfo);','\t\tif (prAdapter->prGlueInfo->fgNvramAvailable) wlanLoadManufactureData(prAdapter, prRegInfo);')
        # IRQ setup failure must stop adapter start; the original ignores it.
        s=sub(s,r'glBusSetIrq\(prDev,\s*NULL,\s*prAdapter->prGlueInfo\);',lambda m: 'if (glBusSetIrq(prDev, NULL, prAdapter->prGlueInfo)) {\n                    pr_err("PD10 MT6620: SDIO IRQ setup failed\\n");\n                    u4Status = WLAN_STATUS_FAILURE;\n                    break;\n                }')
        self.write('common/wlan_lib.c',s)

    def run(self):
        self.config();self.os_header();self.sdio();self.kal();self.cfg80211();self.init();self.platform();self.core()
        self.mod('os/linux/gl_wext.c', guard_wext_private_fields)
        self.mod('os/linux/include/gl_os.h', port_wakelock_os)
        self.mod('os/linux/include/gl_kal.h', port_wakelock_kal)
        self.mod('os/linux/gl_init.c', port_irq_wakeup_init)
        self.mod('os/linux/hif/sdio/sdio.c', port_native_irq_wakeup)
        self.mod('os/linux/gl_kal.c', port_rx_timestamp)
        self.mod('common/wlan_oid.c', port_kernel_stddef)
        self.mod('common/wlan_lib.c', port_bow_guard)
        self.mod('os/linux/include/gl_cfg80211.h', port_sta_testmode_header)
        self.mod('os/linux/include/gl_os.h', port_sta_testmode)
        self.mod('os/linux/gl_cfg80211.c', port_sta_testmode)
        self.mod('os/linux/gl_init.c', port_sta_init)
        self.mod('mgmt/assoc.c', port_assoc_p2p_guard)
        self.mod('mgmt/swcr.c', port_reproducible_build)
        self.mod('nic/nic_pwr_mgt.c', port_reset_guard)
        self.mod('os/linux/gl_cfg80211.c', port_connect_lifecycle)
        self.mod('os/linux/gl_cfg80211.c', port_key_callbacks)
        self.mod('os/linux/gl_init.c', port_key_capabilities)
        self.mod('common/wlan_oid.c', port_key_log_redaction)
        self.mod('nic/nic_tx.c', port_tx_coalescing_buffer)
        self.mod('common/wlan_lib.c', port_fw_download_status)
        self.mod('nic/nic_rx.c', port_rx_wait_response)
        need('RATETAB_ENT(' not in self.read('os/linux/gl_init.c'), 'legacy P2P rate initializer')
        need('<stddef.h>' not in self.read('common/wlan_oid.c'), 'host stddef header in kernel source')
        need(not any(x in self.read('mgmt/swcr.c') for x in ('__DATE__', '__TIME__')), 'nonreproducible build macros')
        for rel in ('os/linux/include/gl_os.h', 'os/linux/include/gl_kal.h'):
            for forbidden in ('<linux/wakelock.h>', 'struct wake_lock ', 'wake_lock_init(', 'wake_lock_destroy(', 'wake_lock_timeout('):
                need(forbidden not in self.read(rel), rel + ': legacy wakelock API ' + forbidden)
        shutil.copyfile(Path(__file__).with_name('pd10-wakeup.h'), self.path/'os/linux/include/pd10-wakeup.h')
        for rel in ('os/linux/gl_init.c','os/linux/gl_kal.c','os/linux/platform.c','os/linux/hif/sdio/sdio.c'):
            s=self.read(rel)
            for forbidden in ('set_fs(', 'get_fs(', '->sme_state', 'MODULE_SUPPORTED_DEVICE(', 'init_timer(&'):
                need(forbidden not in s, rel+': obsolete API '+forbidden)
        shutil.copyfile(Path(__file__).with_name('pd10-compat.h'),self.path/'os/linux/include/pd10-compat.h')
        self.changed.append('os/linux/include/pd10-wakeup.h')
        (self.path/'PD10-PORT-CHANGES.txt').write_text('\n'.join(self.changed)+'\n')
        print('PASS: pinned MT6620 sources transformed (compile/hardware verification separate): '+', '.join(self.changed))


def main():
    p=argparse.ArgumentParser();p.add_argument('source',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
    need((a.source/WLAN/'Makefile').is_file(),'source tree incomplete')
    need(not a.out.exists(),'output source directory already exists; use fresh staging directory')
    shutil.copytree(a.source/WLAN,a.out)
    Port(a.out).run()

if __name__=='__main__':main()
