# PD10 machine integration notes

## Target and status

These sources target QEMU **10.1.0**, pinned by the parent build to
`f8b2f64e2336a28bf0d50b6ef8a7d8c013e9bcf3`. They implement a bounded
Linux laboratory machine called `mt6575-pd10`. They do not emulate the
MediaTek boot ROM, preloader, PMIC, radio RF, display, SGX, or the whole SoC.

The GPT/SYSIRQ host test compiles and executes the actual model C with a small
adapter for QEMU plumbing. It passed locally. A complete QEMU build, its qtest
run, and Linux boot must pass separately; none is implied by that host result.

## Kconfig and Meson

Append to `hw/arm/Kconfig`:

```Kconfig
config MT6575_PD10
    bool
    default y
    depends on TCG && ARM
    select DEVICE_TREE
    select A9MPCORE
    select PL310
    select SERIAL
```

Add to the ARM common source set in `hw/arm/meson.build`:

```meson
arm_common_ss.add(when: 'CONFIG_MT6575_PD10',
                  if_true: files('pd10.c', 'pd10-gpt.c', 'pd10-sysirq.c',
                                 'pd10-uart.c', 'pd10-msdc.c', 'pd10-mt6620.c'))
```

The cache model's Kconfig name is **PL310**, and its QOM type is **l2x0**.
The UART wrapper uses the existing **TYPE_SERIAL / serial_io_ops**, with the
MTK register spacing and extensions around that core. It does not call
`serial_mm_init`; SERIAL_MM is therefore unnecessary for this wrapper.
No UNIMP device is used as a substitute for missing hardware.

Primary API checks were made against the QEMU v10.1.0 files:
`hw/arm/vexpress.c`, `include/hw/arm/boot.h`,
`include/hw/boards.h`, `hw/cpu/a9mpcore.c`,
`hw/char/serial.c`, `hw/char/serial-mm.c`,
`include/hw/char/serial.h`, and the corresponding Kconfig/Meson files.

## Machine contract

- One Cortex-A9 CPU; 480 MiB of RAM starting at 0x01600000.
  Other CPU counts and RAM sizes are rejected.
- A9 private peripherals at 0xc000a000, including SCU and GIC.
  The lab GIC exposes 128 SPIs plus 32 internal interrupts.
- SYSIRQ at 0xc0009050: four 32-bit polarity words. Its GPIO inputs carry
  physical pin levels, and outputs to GIC are input XOR polarity bit.
- GPT at 0xc1002000, console UART at 0xc100c000, l2x0 at 0xc000e000.
- GPT and UART use active-low peripheral pins at SPI57 and SPI54.
  Device-model IRQ outputs are active-high; board inverters connect them
  to the SYSIRQ input pins.
- MSDC0/eMMC at 0xc1220000 and MSDC1/SD at 0xc1230000. They connect
  analogously to SPI47/44; the production PIO hosts poll controller status.
- Named block backends: `-drive if=none,id=emmc,...` and
  `-drive if=none,id=sd,...`. No backend means no card.
  Both are USER-only raw media as defined by the MSDC model.
- `-kernel` requires an explicit `-dtb`. Standard QEMU
  `arm_load_kernel(cpu, machine, bootinfo)` handles `-kernel`,
  `-dtb`, `-append`, and optional `-initrd`.
  Boot ROM/Android Recovery wrapper parsing is not supplied.
- The guest DT uses a reduced lab board. The pinned 8250_mtk driver allocates
  the only UART as ttyS0; its hardware address remains the tablet's UART3.
- Security extensions are disabled for the direct Linux laboratory boot;
  no synthetic security/chip-ID registers or secure monitor are supplied.
- Guest accesses to other physical regions remain unmapped.
- Migration is explicitly blocked for the initial GPT/SYSIRQ/UART models.

Stable QOM paths for tests are `/machine/gpt`, `/machine/sysirq`,
`/machine/uart`, `/machine/emmc`, `/machine/sd`, `/machine/wifi`,
`/machine/a9-peripherals`, and `/machine/l2`.

## GPT contracts and qtest checks

At base 0xc1002000:

| Offset | Meaning |
|---|---|
| 0x00 | IRQ enable, bits 0/1 for GPT1/GPT2 |
| 0x04 | Pending status independent of IRQ enable |
| 0x08 | W1C acknowledge; reads return zero |
| 0x10/0x20 | GPT1/GPT2 control |
| 0x14/0x24 | GPT1/GPT2 clock |
| 0x18/0x28 | GPT1/GPT2 read-only counter |
| 0x1c/0x2c | GPT1/GPT2 compare |

Control: bit0 enable, bit1 self-clearing counter clear, mode 0x00 one-shot,
0x10 repeat, 0x30 free-run. Clock 0 selects 13 MHz, 0x10 selects 32768 Hz;
bit0 selects DIV2, otherwise DIV1. Other divisors and GPT3-6 are unimplemented
and produce an unimplemented-access diagnostic. Fractional time is retained
across counter reads, and periodic scheduling retains phase after delayed
callback delivery.

Required tests:

1. Set GPT2 CLK=0 and CTRL=0x33. Advance virtual time by exactly 1 ms:
   CNT=13000; CTRL reads 0x31.
2. GPT1 CLK=0, CMP=13000, IRQEN=1, CTRL=1:
   no pending before 1 ms; at 1 ms status=1 and IRQ asserts.
   The one-shot stops at count=13000. IRQEN=0 masks without clearing status.
   Writing 1 to ACK clears only GPT1.
3. Repeat mode reasserts after acknowledgement on the following period.
   Channel-specific W1C does not erase the other channel's pending bit.
4. Reset stops timers and clears pending/enable/control/count.
5. SYSIRQ word1 bit25 reverses SPI57; physical high with that bit set
   is deasserted at the GIC, and physical low is asserted.
6. UART LSR at base+0x14 initially reports THRE and TEMT (0x60).
   Standard RX/TX/FIFO/IRQ behavior comes from QEMU's serial core.

The UART stores the MTK extension registers used by 8250_mtk and models
highspeed modes 0/3 with integer timing. Fractional baud correction, DMA
and extended hardware/software flow control are not validated/emulated.
A nonzero UART DMA-enable write is rejected rather than appearing enabled.

## Local validation

Run:

```sh
python3 emulation/qemu/tests/test-gpt-host.py
```

This compiles the real GPT and SYSIRQ source files with warnings as errors
and runs nine groups: 13 MHz/phase, stop-resume-clear/read-only writes,
32-bit wrap, precise one-shot/masking/acknowledge, repeat/W1C isolation,
clock sources/dividers, late callback, invalid-write/reset behavior,
and polarity/word-boundary/reset behavior.

The adapter lives only in `tests/stubs/gpt`. It replaces QOM, memory-region
registration, IRQ sinks and the virtual-clock event queue. It does not validate
QEMU registration, guest bus transactions, ARM execution or Linux boot.
Those remain separate gates in the real qtest and guest workflow.

## SDIO/HIF addition in r4

MSDC3 at 0xc1240000 routes to SPI45. All three MSDC SPI numbers now follow
[non-FPGA MT6575 reference](https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/core/include/mach/mt6575_irq.h):
MSDC0=47, MSDC1=44, MSDC3=45. The Linux hosts use polling.
MT6620 SDIO/HIF is described in the parent MT6620-MODEL.md. Firmware bytes
are checked as a synthetic protocol image, not executed. Lab echo is opt-in.
