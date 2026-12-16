# v32.15 — experimental DL1 transport comparison

Base: `caa7cead77609939151b1053292c73820aa9d66e` (v32.14).
This candidate preserves the existing source-derived analog/clock profile,
D0/D1/D2, default MP3/RTC/alarm and SD/USB ownership. No SGX enablement.

## Hardware sources

MT6575 GPL BSP 3.0.13, `Demeterp/w732_kernel_src` at
`7fc283d1e0b00d51748c824ed7f311609211d8fe`, files
`mt6575_sysram_layout.h`, `mt6575_sysram.c`, `auddrv_register.h`,
`auddrv_kernel_driver.c`, `mt6575_irq.h`, `irq.c`.
The static AUDIO reservation is the 30 KiB tail of SYSRAM bank2 at
`0xc2038000`, excluding the last 2 KiB descriptors. The platform resource
is reserved exclusively; the active ring remains <= 12288 bytes. The two
GDC clocks are enabled only during the SRAM stream. An MFG-owned bank is
rejected, not switched. This is the audio-only static owner, not a generic
allocator for GPU/camera/other SYSRAM clients.
AFE MCU IRQ1 uses SPI91, IRQ_CON/STATUS/CLEAR/CNT1 at 0x3a0/4/8/c. The
low-active BSP source uses SoC polarity inversion and GIC level-high.
Only the target polarity bit and IRQ1 fields are changed/restored. These
source-derived assumptions and MMIO access require physical PD10 validation.

## Test paths

| ALSA | Memory | Progress |
| --- | --- | --- |
| D0 | DRAM | existing poll |
| D3 | SYSRAM | poll |
| D4 | DRAM | IRQ1 + watchdog |
| D5 | SYSRAM | IRQ1 + watchdog |

D1/D2 retain v32.14 delayed SRC2 tests. All six share one PCM owner.
S16_LE stereo, 48 kHz source profile, 32-byte buffer/period alignment.
Do not advertise S32_LE, other rates or DL2 without a matching BSP-backed
route. SYSRAM uses bounded ALSA copy callbacks, never an mmap of MMIO.
IRQ variants require a real IRQ; a full-ring absence or stuck status
causes XRUN, not an invented period. Normal D0 is not auto-promoted.

Use AUDIO SETTINGS -> E: DRAM / SYSRAM / IRQ - TEST. 440 Hz then 1000 Hz
for 3 s each, device and frequency shown during playback. A failed stage
skips the next frequency for the same device. Alarm/STOP cancel the test.
Log `audio-test-matrix.txt` is exported by the existing SD ownership
mechanism. The report differentiates software transfer and audibility.
CLI commands: `/bin/pd10-media test-tone-sysram`, `test-tone-dram-irq`,
`test-tone-sysram-irq`, `test-tone-matrix`; `mp3-play-sysram`,
`mp3-play-dram-irq`, `mp3-play-sysram-irq` take the same MP3 path as
`mp3-play`. Use one at a time; the same PCM lock is enforced.

## Validation and release gate

Run `python3 tools/pd10-quality.py` in the patched worktree, followed by
repo GitHub Actions for ARM builds and Recovery size check (<= 6291456 B).
Do not merge on a failed or missing required check. Verify SRC2 D0/D1/D2,
physical speaker tone, long MP3 and offline alarm on the device. Host
models, IRQ counters, CUR movement and ALSA success are not proof of sound.
