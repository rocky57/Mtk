# Linux guest laboratory

This target uses the project's pinned Linux 5.19-rc4 source at
`9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce`. It copies the current
`pd10-extra-mmc.c`, `pd10-msdc-pio.c` and their policy headers unchanged
into a separate kernel build tree. `out/inputs.json` records those sources'
SHA-256 hashes. The production recovery image and production DT are untouched.

`build-kernel.sh OUTROOT` produces `OUTROOT/out/zImage`, `pd10-qemu.dtb`,
`vmlinux`, `kernel.config` and `build-report.json`. The zImage has an embedded
static ARM PID 1 but **no appended DTB**. QEMU receives the laboratory DT via
`-dtb`. The PD10 decompressor retains RAM base `0x01600000`; the MT6577 machine
initialization skips ACP setup for `yecon,pd10`, as in the production builder.

The DT exposes a single Cortex-A9, GIC, SYSIRQ, GPT, UART3 and three MSDC hosts.
UART3 remains at `0xc100c000`; its Linux console is `ttyS0`, because the
pinned MTK 8250 driver registers the single enabled UART as its first port.
It supplies a fixed 197 MHz source clock and two fixed 3.3 V regulators.
The SD VMCH cycling parameter is disabled for this laboratory variant.
MSDC3 at `0xc1240000` additionally receives a fixed 32.768 kHz clock and three
lines from `pd10-qemu-gpio.c`. This explicitly laboratory-only GPIO provider
stores software levels; the unchanged host still requests the descriptors
and executes its own set/get/delay power sequence. It does not model MT6329,
GPIO pinmux, physical reset, radio power, or the radio's clock input. These
substitutions permit testing the host's software paths without validating
electrical card detection, PLLs or physical signal timing.

The host runner needs two **synthetic USER-only images**:

* eMMC: 7,634,944 sectors of 512 bytes, no boot-area prefix.
* SD: the model's supported SDHC image size (normally 64 MiB).
* On both: sector 0 and sectors 7936 through 7951 contain byte
  `(byte_index_within_sector + LBA) & 255`; other sectors may be zero.

## Storage and timer checks

The static PID 1 mounts proc/sysfs/devtmpfs, checks timer progression, waits
for both MMC devices, checks that the two PD10 drivers actually bound,
validates the eMMC EXT_CSD profile exposed by the driver, and performs direct
read-only block reads of 512 bytes at LBA 0 and 8192 bytes at LBA 7936.
The guest reports PASS only if every byte matches the fixture. The host
runner separately requires every assertion marker and rejects a panic,
Oops, explicit failure, missing result or timeout. Successful compilation
alone is never reported as a successful boot.

The eMMC test uses the unchanged default conservative single-block PIO path.
The SD driver may qualify multi-block PIO reads. Writes, basic DMA,
descriptor DMA, boot-area access and RPMB are outside this guest integration
test. Separate model-level tests cover additional storage paths; those
results remain distinct from both this actual-kernel test and hardware tests.

### SD STOP status regression

Run the same `run-linux.py` command with `--sd-stop-range` for one additional
kernel boot. This selects `pd10-msdc.fault=sd-stop-range` and passes
`pd10-sd-stop-range=1` to PID 1. It is separate from the Wi-Fi negative modes.
The model returns `0x80000b00` on the first explicit CMD12 following a fully
drained, valid SD CMD18, after delivering all requested bytes without a data
error. STOP releases busy normally. Invalid command ranges still fail at
CMD18; partial reads, failed reads and eMMC do not consume the profile.
The profile runs once per machine reset. Controller reset and CMD0 do not
rearm it. Default model runs do not select this status.

This is a deterministic reproduction of the recorded card-status contract.
It does not model an independently advancing card stream, explain the exact
physical overshoot timing, or validate a physical clock rate. R1 retains the
state at command acceptance: TRAN for the read and DATA for its STOP.

The guest requires the production driver's read-only `sd_status` to report
`SD_STOP_OOR_IGNORED count=N last_resp=80000b00` with `N > 0`,
`SD_FIRST_FAILURE=none`, `READ_MULTI=1`, and the same qualified clock above
1 MHz before and after the checked 8192-byte read. The first 512-byte read
permits ordinary driver qualification. If partition probing already consumed
the one-shot status, the successful-request counter still proves it ran.
Every byte must match the synthetic fixture as in the default boot. A
CMD17-only run, an unused profile, or successful data after fallback cannot
satisfy these checks.

PID 1 emits a complete `PD10_LAB_SD_STOP_RANGE=` record containing the count,
raw response, multiblock state, before/after clocks and absence of a first
failure. The runner validates those fields and requires this record before
the final PASS. Its JSON identifies `sd-stop-range-integration`. Native
model, guest-parser and transcript tests remain distinct from this ARM boot.

## SDIO transport checks

The real Linux SDIO core enumerates function 1 with vendor/device
`037a:020a` through the unchanged production `pd10-extra-mmc` host.
`pd10-qemu-sdio.c` is a separate, built-in, laboratory-only SDIO client:

* Enable function 1, set its block size to 256, verify the HIF identity and
  acquire driver ownership through byte CMD52 accesses.
* Generate exactly 159,280 explicitly synthetic bytes. The unchanged
  production `pd10-mt6620-proto.h` builds 78 firmware-download packets;
  the model checks packet layout, sequence, target range and CRC. The client
  requires each matching ACK, sends START and waits for model READY. No
  firmware instructions are executed by this model.
* Send and verify two explicit laboratory loopback records: 93 logical
  bytes in a 96-byte CMD53 byte transfer and 600 logical bytes in a
  768-byte, three-block transfer. Payload and transfer padding are compared.
* Receive the second record through `sdio_claim_irq()` and the real Linux
  `ksdioirqd` polling fallback. The production host has no
  `MMC_CAP_SDIO_IRQ`, so this does not validate physical DAT1/SYSIRQ
  interrupt delivery. The client releases the host while waiting and the
  SDIO core claims it before invoking the callback.
* Release the IRQ, return ownership and disable the function. Cleanup
  errors prevent a successful result.

The loopback is a model extension, disabled by default. The integration
runner explicitly enables `pd10-msdc.wifi-loopback=on`; CID `0xfe` and
the `PD10LAB\0` signature identify laboratory records. It creates no
`wlan0`, performs no scan or association and simulates no access point.
The actual vendor STA driver is not this client: integrating it into this
guest would also require its networking/configuration dependencies and the
additional firmware command/event behavior that it uses. This minimal
guest does not enable that complete path. Bluetooth, RF, SGX 3D, display,
USB and physical PMIC behavior remain outside its coverage.

PID 1 reads the client's read-only `result` parameter under
`/sys/module/pd10_qemu_sdio/parameters/`, verifies the SDIO identity and
its parent address, and requires the actual driver binding for a positive
result. The host runner requires all eight existing storage/timer assertions,
eight additional SDIO assertions and the final PASS in order before accepting
the positive integration test. Storage-only output cannot pass this suite.

Two negative integration modes inject `ownership-timeout` or `fw-no-ready`.
They retain every storage/timer assertion and require the precise failure
phase, errno, completed progress and successful cleanup. Their terminal
record is `PD10_LAB_RESULT=EXPECTED_FAIL`, and the host JSON identifies an
`expected-wifi-failure` test. A successful negative test verifies rejection
of that injected failure; it is not a successful radio bring-up. An ordinary
PASS, another failure, missing storage evidence or contradictory Wi-Fi
success cannot satisfy the negative test.

## Result protocol and execution

PID 1 opens `/dev/kmsg` before mounting devtmpfs and writes one complete,
bounded record per `write()`. The runner accepts only complete LF-terminated
records with the known optional printk prefix, never fragments or substring
matches. `printk.devkmsg=on` prevents the standard userspace printk rate limit
from discarding the suite's markers. Missing records, early terminal markers,
a kernel fault or a timeout remain failures.
The host also rejects a spontaneous nonzero emulator exit, even with a
complete guest transcript. Its own requested SIGTERM/SIGKILL shutdown is
recorded separately; a positive exit code during that shutdown still fails.

Example after compiling the custom QEMU machine and generating the fixtures:

```bash
bash emulation/qemu/build-kernel.sh "$HOME/.cache/mtk-pd10-qemu/linux"
python3 emulation/qemu/run-linux.py \
  --qemu /path/to/qemu-system-arm \
  --kernel-dir "$HOME/.cache/mtk-pd10-qemu/linux/out" \
  --emmc /path/to/emmc-user.raw --sd /path/to/sd.raw \
  --log /path/to/linux-boot.log --timeout 180
```

Run the same command with distinct log paths and, respectively,
`--expect-wifi-failure ownership-timeout` and
`--expect-wifi-failure fw-no-ready` for the two negative integration cases.
The runner supplies the corresponding model property and PID 1 argument;
there is no manual fixture substitution or weaker storage gate.

Two smaller native test suites can run without QEMU or an ARM toolchain:

```bash
python3 emulation/qemu/guest/test-runner.py
python3 emulation/qemu/guest/test-sdio-client.py
```

The first tests host result parsing with process fixtures and the actual
PID 1 record emitter with a pipe. The second compiles the actual laboratory
SDIO client against the actual pure-C HIF model, with an explicit host API
shim, and checks its positive path and injected failures. That shim is not
Linux's MMC/SDIO core and does not execute controller MMIO. Native test
success cannot replace compilation and the three actual ARM guest boots.
