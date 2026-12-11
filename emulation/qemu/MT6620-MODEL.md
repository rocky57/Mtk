# MT6620 SDIO/HIF protocol model — r4

`overlay/hw/arm/pd10-mt6620.c` is the production model, compiled unchanged by
both QEMU and the host tests. It has no QEMU dependency. The MSDC wrapper owns
card selection, CMD5/RCA, command/data interrupts, bus-width checks and PIO
staging; this file owns the SDIO function and HIF protocol state.

**This is a protocol laboratory. It does not execute the MT6620 firmware CPU,
decrypt firmware, emulate WMT/STP UART or Bluetooth, implement RF, scan an AP,
associate, negotiate WPA or create a working `wlan0`.** `WLAN_READY` means the
model accepted the complete supported download/start protocol. Synthetic test
bytes are deliberately not represented as a bootable or authenticated image.

## Source contracts

The model was compared with the following primary sources:

- MediaTek MT6620, commit `ebc1b2bf704c79438b277c673d411fc6258be6a6`:
  [HIF register map](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic/mt6620_reg.h),
  [HAL read-clear/W1C and port access](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic/hal.h),
  [init commands/events](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic_init_cmd_event.h),
  [runtime commands](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic_cmd_event.h),
  [firmware download consumer](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/common/wlan_lib.c),
  [SDIO IDs and block setup](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/os/linux/hif/sdio/sdio.c).
- Target Linux, commit `9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce`:
  [CCCR/FBR/R5 definitions](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/include/linux/mmc/sdio.h),
  [actual CIS parser](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/drivers/mmc/core/sdio_cis.c).
- The repository's `current/payload/module/pd10-mt6620-proto.h` defines the
  supported PD10 image profile; `network/mt6620/port.py` retains the vendor
  protocol and supplies the native SDIO access implementation.

## SDIO profile

The function ID is vendor `037a`, device `020a`, function 1, nonstandard class
0. The CIS is a **synthetic standards-compliant profile**, not a recovered
physical CIS dump. There is no fabricated MAC address or board calibration.

| Address, function 0 | Model behavior |
| --- | --- |
| `00`, `01` | CCCR/SDIO revision `22` (1.20/1.20), SD physical revision 1.10 |
| `02`, `03` | IOEx/IORx: function 1 enable/readiness, only bit 1 supported |
| `04`, `05` | IENx master/function gates and INTx function pending |
| `06` | Function abort or card reset; unsupported function rejected |
| `07` | One/four-bit bus width and DAT3 pull-up-disable bit |
| `08` | Multi-block and interrupt-during-four-bit capabilities; E4MI writable |
| `09..0b` | Common CIS pointer `001000` |
| `10..11`, `110..111` | Function 0/1 block-size registers, initially zero |
| `109..10b` | Function 1 CIS pointer `001100` |
| `12..16`, FBR capability fields | No high-speed, UHS, CSA or power-selection support |

Common FUNCE advertises max block size 512 and 25MHz. Function FUNCE is the
42-byte SDIO1.1+ layout: max block size 512 at bytes12/13 and an enable timeout
of 100ms at bytes28/29. Function enable is immediate in this model; real timing
and analog power sequencing are outside its scope. Unknown addresses and
unsupported operations fail with R5 errors. Reserved advertised capability
fields read zero. Read-only CIS cannot be overwritten.

CMD52 returns the R5 error flags or a byte in the low eight bits. RAW writes
return the resulting register value. Function 1 byte access is limited to
non-destructive control registers, including the vendor ownership operation
at WHLPCR byte1 (`addr5`, write2=claim, write1=release). FIFO and read-clear
status/credit access require CMD53. CMD53 function0 access is not implemented.

`validate()` is non-mutating and returns only R5 error bits. It checks function,
enable, ownership, address, direction, length, FIFO availability and injected
transport failures. The wrapper must validate CMD53 byte/block counts and
call `cmd53()` once for a complete staged write. Reads copy the full record
and apply side effects once. The model does not roll back an already committed
read after a later host PIO reset. Partial writes do not reach the core.

## HIF registers and interrupts

| Register | Offset | Implemented contract |
| --- | --- | --- |
| WCIR | `00` | Chip6620, revision1, POR bit; READY only after valid complete start |
| WHLPCR | `04` | bit9 claim driver ownership; bit8 release/read driver-owned; bit0 enable IRQ, bit1 disable IRQ |
| WSDIOCSR | `08` | Stored reinitialization-enable bit0; no firmware CPU reset emulation |
| WHCR | `0c` | INT clear mode and selected control bits; enhanced RX mode rejected |
| WHISR | `10` | Latched RX0/RX1/TX completion and ownership-return status |
| WHIER | `14` | HIF interrupt mask |
| WASR | `18` | Readable abnormal status; unsupported transactions return R5 errors |
| WTSR0/1 | `20/24` | Six read-clear byte counters, TC0..3 / TC4..5 |
| WTDR0/1 | `28/2c` | Fixed-address atomic TX packet ports |
| WRDR0/1 | `30/34` | Fixed-address atomic RX packet ports |
| WRPLR | `48` | Logical length of head RX0/RX1 packet in low/high 16 bits |

WHCR bit1=0 gives WHISR read-clear; bit1=1 selects selective W1C. `validate`
and WRPLR reads never clear status or consume a packet. Enqueue latches RX
status. Dequeuing clears that port's RX bit and relatches it if another packet
remains. Clearing interrupt status does not itself dequeue data. TX completion
counts are separate from the interrupt latch.

INTx reflects HIF status after WHIER and WHLPCR gates. The external IRQ also
requires both CCCR IENx master and function1 bits. Reads of masked/cleared
status do not fabricate interrupt delivery. This is a deterministic contract,
not an electrical timing or asynchronous clock-domain model.

## Firmware download

The supported PD10 profile has destination `10008000`, exactly 159280 bytes,
2048-byte chunks except the last, and sequences1..78. DOWNLOAD is the actual
8-byte INIT HIF header followed by address/length/CRC32/data-mode and bytes.
Mode must be `80000001` (encrypted flag plus ACK request). The model verifies
the wire CRC32, address, order, count, reserved fields and zero padding, stores
accepted bytes, and never advances progress on a rejected chunk. It recognizes
the encryption flag without decrypting or running the bytes.

The result is the actual 8-byte INIT command-result envelope: declared length8,
event ID1, request sequence and status0(success),1(parameters),2(CRC) or4(unknown
command). A successful SDIO transfer can therefore contain a firmware failure;
the caller must check the event. Unknown initialization commands cannot set
READY. No query-pending-error/access-register firmware interpreter is provided.

START is CID2, sequence79, length16, override/address zero. Before complete
download it is rejected. A valid start sets the model's READY unless the
`fw-no-ready` scenario is active, and leaves no extra ACK in RX0. This supports
the actual vendor consumer's start/READY polling sequence.

TX physical lengths are DWORD-aligned, with optional negotiated-block padding.
RX accepts a full exact byte-mode record, its DWORD-rounded length or its
negotiated-block-rounded length; output padding is zero. Partial records and
other overreads fail without dequeue. Logical length is at most4095, physical
length at most4096. RX has two eight-record queues; runtime TX has an eight-record
observation queue. These capacities are laboratory limits, not claimed silicon
resource sizes. Completed init commands and loopback return one TC0 credit;
ordinary runtime commands return their TC credit only when explicitly consumed.
Unread completion counters apply backpressure at255 instead of wrapping.

## Runtime observation and explicit loopback

Ordinary runtime TX supports the vendor eight-byte `WIFI_CMD_T` envelope:
12-bit byte count, zero Ethernet offset, command packet type1, TC0..5,
CID, set/query, sequence, reserved byte. TC4 uses WTDR1, other TCs use WTDR0.
`take_tx()` returns the actual accepted bytes and releases one credit. It does
not invent a firmware response to that CID. Ethernet/802.11 data packet
formats, aggregation and a STA firmware state machine are not implemented.

`inject_rx()` supplies explicit synthetic RX records, including malformed init
ACKs for negative tests. It requires enabled function1 and driver ownership;
it deliberately does not require READY so the real init-event parser can be
tested. It changes no firmware progress or READY state. Both injection and
observation APIs are bounded and non-destructive on a failed operation.

The separate `lab_loopback` option defaults to false. The QEMU wrapper exposes
it as `pd10-msdc.wifi-loopback`; the Linux lab suite opts in explicitly. The
synthetic wire format is:

| Bytes | Meaning |
| --- | --- |
| 0..1 | Little-endian logical length |
| 2..3 | Zero |
| 4 | Laboratory CID `fe`, not a vendor firmware command |
| 5 | Caller sequence |
| 6..7 | Zero |
| 8..15 | Eight bytes `PD10LAB` followed by NUL |
| 16 onward | Caller payload; outside logical length, padding must be zero |

Only this explicit format is reflected to RX0 when enabled. It tests bytes,
padding, queues, credit return and IRQ handling. It never indicates successful
Wi-Fi association or network encryption. Enabling loopback does not make
unknown ordinary firmware commands succeed.

## Faults and reset

| Fault string | Deterministic effect |
| --- | --- |
| `none` | Normal model contract |
| `ownership-timeout` | Claim write accepted but ownership bit remains clear |
| `fw-crc` | A valid download receives CRC failure status; progress unchanged |
| `fw-drop-ack` | Download accepted but its result event withheld |
| `fw-bad-ack` | Result event has the wrong sequence |
| `fw-bad-length` | Actual 8-byte event declares length0 |
| `fw-no-ready` | Valid complete START does not set READY |
| `tx-no-credit` | Credits hidden and new TX rejected, existing counters retained |
| `rx-truncated` | Announced queued record cannot be transferred; R5 error, no partial data/dequeue |
| `cmd53-crc` | CMD53 fails with R5 command-CRC error before transfer/side effects |

Faults persist until changed, rather than disappearing after one read. Unknown
fault names fail configuration. `reset()` accepts uninitialized storage and
clears properties; the board reapplies them. CMD52 card reset preserves the
selected scenario/loopback but resets card/function state. Function disable
resets HIF/download/queues in this model. A function abort leaves already
committed firmware/data intact; its purpose is discarding the wrapper's partial
transaction. This distinction is covered by host and wrapper tests.

## Verification and limits

Run `python3 emulation/qemu/tests/test-mt6620-host.py --sanitize`.
The exact model passes **15 host test groups** with `-Wall -Wextra -Werror`,
AddressSanitizer and UndefinedBehaviorSanitizer. Only LeakSanitizer is disabled
under the workspace tracer; the model performs no heap allocation.

All78 firmware CRC values are generated independently with Python/zlib. The
C harness separately serializes headers and compares them byte for byte with
the production PD10 firmware helper. Negative cases alter CRC, ordering,
addresses, modes, padding, event fields and queue conditions. Other groups
exercise CIS parsing, CMD52, ownership, read-clear/W1C gates, exact/padded RX,
queue wrap/overflow, runtime TC routing, credit saturation, faults and reset.

Separate `test-wifi-vendor.py` tests the real pinned vendor functions and the
production port transformations; the MSDC/guest/qtest suites test other
integration boundaries. A native host harness is not a QEMU run or a Linux
boot. None of these tests alone qualifies the physical tablet, NVRAM, RF,
WPA2, DHCP or Bluetooth. Actual QEMU and Linux guest results must be reported
from their own Actions run, with this limited scope intact.
