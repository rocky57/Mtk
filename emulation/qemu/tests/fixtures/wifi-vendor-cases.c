/* SPDX-License-Identifier: GPL-2.0-only */
/* Included after the genuine vendor functions by test-wifi-vendor.py. */
static UINT_8 firmware[PD10_MT6620_FW_SIZE];

static void prepare(const char *fault)
{
    pd10_mt6620_reset(&model);
    assert(pd10_mt6620_set_fault(&model, fault));
    memset(&adapter, 0, sizeof adapter);
    memset(&glue, 0, sizeof glue);
    memset(msdu, 0xa5, sizeof msdu);
    memset(coalescing, 0xa5, sizeof coalescing);
    allocated = freed = claim_depth = tx_writes = rx_reads = register_reads = 0;
    tick = delayed_ms = 0;
    fgIsBusAccessFailed = removed = fail_alloc = fail_port_read = false;
    function.cur_blksize = 256;
    glue.rHifInfo.func = &function;
    adapter.prGlueInfo = &glue;
    adapter.pucCoalescingBufCached = coalescing;
    adapter.u4CoalescingBufCachedSize = sizeof coalescing;
    adapter.rTxCtrl.pucTxCached = (PUINT_8)msdu;
    adapter.rTxCtrl.u4TxCachedSize = sizeof msdu;
    nicTxInitialize(&adapter);
    nicTxInitResetResource(&adapter);
    assert(adapter.rTxCtrl.rFreeMsduInfoList.u4NumElem == CFG_TX_MAX_PKT_NUM);
    for (unsigned i = 0; i < sizeof firmware; i++) firmware[i] = (UINT_8)(i * 13 + (i >> 8) * 7 + 19);
    /* Enable real function1 and program its FBR block-size registers. */
    assert(!(pd10_mt6620_cmd52(&model, 0x80000402u) & 0xff00u));
    assert(!(pd10_mt6620_cmd52(&model, 0x80022000u) & 0xff00u));
    assert(!(pd10_mt6620_cmd52(&model, 0x80022201u) & 0xff00u));
    register_write(0x04, 0x200);
    assert(register_read(0x04) & 0x100);
}

static void finish(void)
{
    assert(allocated == freed);
    assert(claim_depth == 0);
}

static void full_firmware(void)
{
    unsigned chunks = 0;
    assert(!(register_read(0) & BIT(21)));
    for (unsigned off = 0; off < sizeof firmware; off += CMD_PKT_SIZE_FOR_IMAGE) {
        unsigned count = sizeof firmware - off;
        if (count > CMD_PKT_SIZE_FOR_IMAGE) count = CMD_PKT_SIZE_FOR_IMAGE;
        assert(wlanImageSectionDownload(&adapter, PD10_MT6620_FW_BASE + off,
                                       count, firmware + off) == WLAN_STATUS_SUCCESS);
        chunks++;
        assert(model.firmware_received == off + count);
        assert(!memcmp(model.firmware_image + off, firmware + off, count));
        assert(last_wire_len == roundup(count + 24, 256));
        assert(last_wire[4] == 1 && last_wire[5] == chunks);
        for (unsigned i = count + 24; i < last_wire_len; i++) assert(last_wire[i] == 0);
        assert(!(register_read(0) & BIT(21)));
    }
    assert(chunks == 78 && tx_writes == 78 && rx_reads == 78);
    assert(!memcmp(model.firmware_image, firmware, sizeof firmware));
    assert(wlanConfigWifiFunc(&adapter, FALSE, 0) == WLAN_STATUS_SUCCESS);
    assert(tx_writes == 79 && last_wire_len == 16 && last_wire[4] == 2 && last_wire[5] == 79);
    assert(register_read(0) & BIT(21));
    finish();
}

static void ack_packet(unsigned declared, unsigned length, unsigned eid,
                       unsigned sequence, unsigned status, WLAN_STATUS expected)
{
    UINT_8 bytes[9] = {declared, declared >> 8, eid, sequence, status, 0, 0, 0, 0};
    prepare("none");
    assert(pd10_mt6620_inject_rx(&model, 0, bytes, length) == 0);
    assert(wlanImageSectionDownloadStatus(&adapter, 1) == expected);
    finish();
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (!strcmp(argv[1], "firmware")) {
        prepare("none");
        full_firmware();
    } else if (!strcmp(argv[1], "original-null")) {
        prepare("none");
        (void)wlanImageSectionDownload(&adapter, PD10_MT6620_FW_BASE, 2048, firmware);
        abort();
    } else if (!strcmp(argv[1], "runtime-commands")) {
        static const unsigned lengths[] = {8, 12, 16, 252, 256, 260, 512, 1024, 4092};
        UINT_8 seen[4096];
        prepare("none");
        full_firmware();
        (void)register_read(MCR_WTSR0);
        (void)register_read(MCR_WTSR1);
        nicTxResetResource(&adapter);
        for (unsigned tc = 0; tc < TC_NUM; tc++) {
            for (unsigned j = 0; j < sizeof lengths / sizeof lengths[0]; j++) {
                unsigned length = lengths[j];
                P_CMD_INFO_T c = cmdBufAllocateCmdInfo(&adapter, length);
                UINT_32 release[2] = {0, 0};
                UINT_8 before = adapter.rTxCtrl.rTc.aucFreeBufferCount[tc];
                size_t received = 0;
                c->u2InfoBufLen = length;
                c->eCmdType = COMMAND_TYPE_GENERAL_IOCTL;
                c->pucInfoBuffer[4] = 0x7d; /* opaque lab-captured CID, no completion */
                c->pucInfoBuffer[5] = 1;
                c->pucInfoBuffer[6] = 17 + j;
                for (unsigned i = 8; i < length; i++) c->pucInfoBuffer[i] = (UINT_8)(i * 11 + tc);
                assert(nicTxAcquireResource(&adapter, tc) == WLAN_STATUS_SUCCESS);
                assert(nicTxCmd(&adapter, c, tc) == WLAN_STATUS_SUCCESS);
                assert(!fgIsBusAccessFailed);
                assert(last_wire_port == (tc == TC4_INDEX ? MCR_WTDR1 : MCR_WTDR0));
                assert(pd10_mt6620_take_tx(&model, seen, sizeof seen, &received) == 0);
                assert(received == length && !memcmp(seen, c->pucInfoBuffer, length));
                assert(seen[0] == (length & 255) && seen[1] == (length >> 8));
                assert(seen[2] == 0 && seen[3] == ((tc << 2) | 0x40));
                HAL_READ_TX_RELEASED_COUNT((&adapter), release);
                for (unsigned i = 0; i < TC_NUM; i++)
                    assert(((UINT_8 *)release)[i] == (i == tc ? 1 : 0));
                assert(nicTxReleaseResource(&adapter, (UINT_8 *)release));
                assert(adapter.rTxCtrl.rTc.aucFreeBufferCount[tc] == before);
                assert(register_read(MCR_WRPLR) == 0); /* no invented firmware response */
                cmdBufFreeCmdInfo(&adapter, c);
            }
        }
        finish();
    } else if (!strcmp(argv[1], "runtime-rx")) {
        static const unsigned lengths[] = {4, 8, 255, 256, 257, 511, 512, 1023};
        UINT_8 input[1024], output[1200];
        UINT_32 received;
        prepare("none");
        full_firmware();
        for (unsigned port = 0; port < 2; port++) {
            for (unsigned j = 0; j < sizeof lengths / sizeof lengths[0]; j++) {
                unsigned length = lengths[j];
                for (unsigned i = 0; i < sizeof input; i++) input[i] = (UINT_8)(i * 17 + j + port);
                memset(output, 0xa5, sizeof output);
                received = 0;
                assert(pd10_mt6620_inject_rx(&model, port, input, length) == 0);
                assert(nicRxWaitResponse(&adapter, port, output + 16, sizeof output - 32,
                                         &received) == WLAN_STATUS_SUCCESS);
                assert(received == length && !memcmp(output + 16, input, length));
                for (unsigned i = 0; i < 16; i++) assert(output[i] == 0xa5);
                for (unsigned i = 16 + length; i < sizeof output; i++) assert(output[i] == 0xa5);
            }
            assert(pd10_mt6620_inject_rx(&model, port, input, 64) == 0);
            unsigned before = rx_reads;
            assert(nicRxWaitResponse(&adapter, port, output, 63, &received) == WLAN_STATUS_FAILURE);
            assert(rx_reads == before);
            assert(nicRxWaitResponse(&adapter, port, output, 64, &received) == WLAN_STATUS_SUCCESS);
            assert(received == 64 && !memcmp(output, input, 64));
        }
        finish();
    } else if (!strcmp(argv[1], "ack-valid")) {
        ack_packet(8, 8, 1, 1, 0, WLAN_STATUS_SUCCESS);
    } else if (!strcmp(argv[1], "ack-header-old")) {
        ack_packet(0, 8, 1, 1, 0, WLAN_STATUS_SUCCESS);
        ack_packet(7, 8, 1, 1, 0, WLAN_STATUS_SUCCESS);
    } else if (!strcmp(argv[1], "ack-header-fixed")) {
        for (unsigned count = 0; count <= 9; count++) {
            if (count != 8) ack_packet(count, 8, 1, 1, 0, WLAN_STATUS_FAILURE);
        }
    } else if (!strcmp(argv[1], "ack-truncated")) {
        for (unsigned length = 1; length < 8; length++)
            ack_packet(length, length, 1, 1, 0, WLAN_STATUS_FAILURE);
        ack_packet(9, 9, 1, 1, 0, WLAN_STATUS_FAILURE);
    } else if (!strcmp(argv[1], "ack-fields")) {
        ack_packet(8, 8, 2, 1, 0, WLAN_STATUS_FAILURE);
        ack_packet(8, 8, 1, 2, 0, WLAN_STATUS_FAILURE);
        for (unsigned status = 1; status <= 4; status++)
            ack_packet(8, 8, 1, 1, status, WLAN_STATUS_FAILURE);
    } else if (!strcmp(argv[1], "download-faults")) {
        const char *faults[] = {"fw-crc", "fw-drop-ack", "fw-bad-ack", "fw-bad-length"};
        for (unsigned i = 0; i < sizeof faults / sizeof faults[0]; i++) {
            prepare(faults[i]);
            assert(wlanImageSectionDownload(&adapter, PD10_MT6620_FW_BASE,
                                           2048, firmware) == WLAN_STATUS_FAILURE);
            assert(!(register_read(0) & BIT(21)));
            assert(tx_writes == 1);
            finish();
        }
    } else if (!strcmp(argv[1], "bus-error")) {
        UINT_8 ack[8] = {8, 0, 1, 1, 0, 0, 0, 0};
        prepare("none");
        assert(pd10_mt6620_inject_rx(&model, 0, ack, 8) == 0);
        fail_port_read = true;
        assert(wlanImageSectionDownloadStatus(&adapter, 1) == WLAN_STATUS_FAILURE);
        assert(fgIsBusAccessFailed && rx_reads == 1);
        finish();
        prepare("none");
        removed = true;
        assert(wlanImageSectionDownloadStatus(&adapter, 1) == WLAN_STATUS_FAILURE);
        assert(rx_reads == 0);
        finish();
    } else if (!strcmp(argv[1], "rx-read-error-old") || !strcmp(argv[1], "rx-read-error-fixed")) {
        UINT_8 ack[8] = {8, 0, 1, 1, 0, 0, 0, 0}, output[8];
        UINT_32 received = 777;
        bool fixed = !strcmp(argv[1], "rx-read-error-fixed");
        prepare("none");
        assert(pd10_mt6620_inject_rx(&model, 0, ack, 8) == 0);
        memset(output, 0xa5, sizeof output);
        fail_port_read = true;
        assert(nicRxWaitResponse(&adapter, 0, output, sizeof output, &received) ==
               (fixed ? WLAN_STATUS_FAILURE : WLAN_STATUS_SUCCESS));
        assert(fgIsBusAccessFailed && rx_reads == 1);
        assert(received == (fixed ? 0u : 8u));
        for (unsigned i = 0; i < sizeof output; i++) assert(output[i] == 0xa5);
        finish();
    } else if (!strcmp(argv[1], "credit-timeout")) {
        prepare("none");
        adapter.rTxCtrl.rTc.aucFreeBufferCount[0] = 0;
        assert(nicTxPollingResource(&adapter, 0) == WLAN_STATUS_FAILURE);
        assert(delayed_ms == NIC_TX_RESOURCE_POLLING_TIMEOUT * NIC_TX_RESOURCE_POLLING_DELAY_MSEC);
        assert(nicTxPollingResource(&adapter, TC_NUM) == WLAN_STATUS_FAILURE);
        assert(tx_writes == 0);
        finish();
    } else if (!strcmp(argv[1], "allocation-failure")) {
        prepare("none");
        fail_alloc = true;
        assert(wlanImageSectionDownload(&adapter, PD10_MT6620_FW_BASE,
                                       2048, firmware) == WLAN_STATUS_FAILURE);
        assert(tx_writes == 0 && allocated == 0);
        assert(wlanConfigWifiFunc(&adapter, FALSE, 0) == WLAN_STATUS_FAILURE);
        finish();
    } else if (!strcmp(argv[1], "sdio-bounds")) {
        UINT_8 bytes[512] = {0};
        prepare("none");
        assert(!kalDevPortWrite(&glue, MCR_WTDR0, 257, bytes, 256));
        assert(!kalDevPortRead(&glue, MCR_WRDR0, 257, bytes, 256));
        assert(!kalDevPortWrite(&glue, MCR_WTDR0, 0, bytes, 512));
        assert(!kalDevPortRead(&glue, MCR_WRDR0, 0, bytes, 512));
        assert(!kalDevPortWrite(&glue, MCR_WTDR0, 1, NULL, 512));
        assert(!kalDevPortRead(&glue, MCR_WRDR0, 1, NULL, 512));
        function.cur_blksize = 0;
        assert(!kalDevPortWrite(&glue, MCR_WTDR0, 16, bytes, 512));
        assert(!kalDevPortRead(&glue, MCR_WRDR0, 16, bytes, 512));
        assert(tx_writes == 0 && rx_reads == 0);
        finish();
    } else {
        fprintf(stderr, "unknown case: %s\n", argv[1]);
        return 2;
    }
    printf("PASS vendor/model %s\n", argv[1]);
    return 0;
}
