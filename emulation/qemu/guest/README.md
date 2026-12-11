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

The DT exposes a single Cortex-A9, GIC, SYSIRQ, GPT, UART3 and two MSDC hosts.
UART3 remains at `0xc100c000`; its Linux console is `ttyS0`, because the
pinned MTK 8250 driver registers the single enabled UART as its first port.
It supplies a fixed 197 MHz source clock and two fixed 3.3 V regulators.
The SD VMCH cycling parameter is disabled for this laboratory variant.
Those substitutions permit testing the actual host drivers without claiming
that MT6329, PLLs, electrical card detection or physical signal timing work.

The host runner needs two **synthetic USER-only images**:

* eMMC: 7,634,944 sectors of 512 bytes, no boot-area prefix.
* SD: the model's supported SDHC image size (normally 64 MiB).
* On both: sector 0 and sectors 7936 through 7951 contain byte
  `(byte_index_within_sector + LBA) & 255`; other sectors may be zero.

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
descriptor DMA, boot-area access, RPMB, MT6620 Wi-Fi/Bluetooth, SGX 3D,
display, USB and PMIC behavior are outside this guest integration test.
Separate model-level tests may cover some storage error paths; this guest
does not convert those into physical-device validation.

Example after compiling the custom QEMU machine and generating the fixtures:

```bash
bash emulation/qemu/build-kernel.sh "$HOME/.cache/mtk-pd10-qemu/linux"
python3 emulation/qemu/run-linux.py \
  --qemu /path/to/qemu-system-arm \
  --kernel-dir "$HOME/.cache/mtk-pd10-qemu/linux/out" \
  --emmc /path/to/emmc-user.raw --sd /path/to/sd.raw \
  --log /path/to/linux-boot.log --timeout 180
```
