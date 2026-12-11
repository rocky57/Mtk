# PD10 v25 — audit and integration status

This is the source baseline for the **external SD diagnostic chain**, not a
complete production MT6575 BSP. Target ARM and hardware tests are required.
Legacy reference: GS202 / MT6575 3.0.13; same SoC, different board.

| Area | Vendor reference | v25 implementation | Gap / qualification |
|---|---|---|---|
| CPU/MMU/RAM | stock + prior v18 test | inherited pinned 5.19-rc4 | single CPU, same timer and rodata workaround |
| Timer/GIC | vendor GPT and sysirq | inherited | no full IRQ/timer validation, no TWD |
| CCF | clock manager / clock enum | shared onecell provider, MSDC1 and I2C2 gates, WPLL source1 | other gate groups, PLL and suspend not implemented |
| GPIO | GPIO 16-bit banks | 232 lines, direction/input/output/pull | no board pin routing or EINT mapping |
| Pinctrl | vendor 5 x 3-bit mode fields | per-pin numeric mux, pin configuration, gpio ranges | actual alternate functions/pin groups not known; no default state changes |
| I2C | mt6575-i2c | I2C2 channel1 FIFO PIO, bounded polling, repeated start | only PMIC 0x60; no DMA, IRQ, bus recovery or other addresses |
| PMIC | bank0, upmu_common, upmu_hw | CID check, regmap, VMCH/VGP CON1 (0xab/0xaf), voltage selector read, QI_EN, guarded enable | board rail map inferred from eMMC vendor profile; no voltage changes or full PMIC MFD, no charger, RTC, IRQ or battery driver |
| MSDC1 | vendor sd.c, mt6575_sd.h | source1/ECO, power dependencies, reset, pad pulls/SMT, tuning defaults, PATCH0/1, one/four-bit legacy PIO, bounded polling | no DMA, IRQ/card-detect, high-speed or voltage switching; no eMMC/SDIO hosts |
| SD logging | v22/v24 | read-only mount first, marker + card CID gate, sync, staged log snapshots | requires real card and PMIC/SD function; card should have no important data |
| RAM diagnostics | new | ramoops + console/pmsg and snapshots in tmpfs | RAM retention on reset unverified; cannot recover without a transport |
| UART | upstream | inherited console, capture script | requires accessible TX test pad and matched voltage |
| Framebuffer | stock fb ioctl report | ARGB8888, 1024x600, stride 4096, full 0x4c0000 region | simplefb only; LCD/DPI/SMI/backlight not initialized |
| USB | vendor MUSB | not ported | needs MT6575 glue/PHY, power/clock and gadget validation |
| EINT | vendor EINT | not ported | IRQ domain, polarity, debounce, actual board pin map |
| Power domains/reset | vendor clock/power manager | not ported | SPM/MMSYS sequence and clock dependencies |
| Other peripherals | stock | not ported | touch, Wi-Fi, sound, GPU, camera |

## Design decisions

- Driver activation from PID1 after RAM log setup, with one kernel ABI and five modules.
- `display` and `safe` images share the exact zImage, differ in DTB; safe skips all five modules.
- PMIC register CON1 offset, voltage and enable bits checked against vendor upmu_hw.h and upmu_common.c. If a regulator is not already configured for 3.3V, stop instead of guessing its board voltage. If hardware control is selected, do not force software control. Physical rail assignment on PD10 remains unverified.
- The MSDC1 mux uses controller ECO (read after gate), not a guessed SoC revision from Android. On older shared-mux hardware refuse source change unless source 1 already selected; on later ECO set only MSDC1 field. WPLL kept on; no changes to CPU or DDR PLLs.
- Only dedicated external MSDC1 register range, no eMMC DT host. SD writes limited to CMD24 for the marked SD with matching CID, no erase. No format/repair or direct eMMC writes. Card detection is fixed present: insert before boot, don't hot-swap.
- Kernel `rodata=off nohlt nohz=off highres=off maxcpus=1 nosmp` retained for this experimental diagnostic build, not production.
- Driver timeout cannot recover from a hardware interconnect hang or permanently blocked syscall.
- No assertions about hardware operation from host-side compilation.

## v26: native display path (implemented, not hardware-confirmed)

| Old driver capability | v26 implementation | Remaining gap |
|---|---|---|
| LCD/SMI/DPI clock gates | Shared CCF provider, MM1 LARB0/1 EMI and gates, LCD/DPI, PWM2 | Full clock tree/refcounts for other devices not ported |
| MM1 power domain | SC power-on sequence, bounded poll; E2/E3 documented MDPLL/mux setup | E1 RTC/AUDPLL power-off/on and genpd suspend not ported |
| MIPI/DPI PLL | Analog clock, isolation, LDO, bandgap, route and stock PLL divisors | No measured PLL lock/frequency, refuse if RX is active |
| LCD engine | Wait idle, disable LCD interrupts; no LCD writeback DMA | Full six-layer LCD compositor not ported |
| DPI | RGB565 direct scanout, geometry, pitch, FIFO, timing, FB0 address | M4U translation state and SMI QoS not yet verified |
| Panel | PD10 stock 1024x600, GPIO52/12/49/51, mux19/21 | No separate bridge bus register programming; stock GPIO sequence only |
| VSYNC | One-shot IRQ, raw status/error/checksum logging | No tear-free page flipping; not proof of correct signal |
| Backlight | Second PWM FIFO channel, backlight class, initial 16/64 duty | Board electrical verification pending |
| Console | tty0 and UART, fbcon map:0 nodefer, framebuffer registered after DPI initialization | Not an early hardware console before PID1 |
| Storage and diagnostics | All five v25 modules retained; display before SD; staged logs; no automatic reboot after saving | SD not yet proven on hardware; ramoops requires surviving reset |

RGB565 scanout is deliberately at 0x1fac0000, after the stock 0x4c0000 ARGB buffer, inside the reserved 10 MiB. It is not a regression or a claim that the Android compositor uses RGB565. The native driver initializes the hardware, then registers the stock Linux 5.19 simplefb frontend via platform_data. No blind write to an unknown M4U or SMI QoS register. No eMMC host. No USB/EINT/touch/audio/GPU full port. The target ARM build is required before flashing; host x86 tests are only API/compile/link checks, not SoC emulation.

## v27 changes to the v26 baseline

- MM1 E1 RTC ABB 32k + AUDPLL sequence, shared mux switch with bounded busy waits; E2/E3 kept. Only MM1 power-on, not full genpd or suspend/power-off.
- EINT irqdomain (32 hardware lines, only verified AP line 6 mapped), mask/ack/edge/level and polarity. Parent SPI96 active high; other AP lines remain masked, modem domains untouched.
- I2C0/GT827 at 0x5d, vendor-specific register protocol, 5 MT slots. GPIO75/86 and VGP2 at 3.0 V as recovered from stock. Exact stock variant 3 config (volatile controller registers, no firmware update), normal calibration; no generic I2C scanning.
- VGP2 only changes voltage selector if rail not active/requested. VUSB fixed 3.3 V. Verify actual PMIC status, preserve shared enable state. PMIC ID gate retained.
- USB2 PHY power/recover from stock disassembly, UPLL and gate9, VUSB. Preserve slew trim; no frequency-meter calibration yet. Upstream MUSB W1C interrupt glue patched to match PD10, skip unverified toggle registers, PIO and peripheral-only. CDC ACM output, not host, OTG, charging control, DMA or ADB.
- Narrow direct DPI M4U bypass at LARB1+0x200 bit2, after DPI/LCD stop; based on MT6575 port IDs and MT6577 register definitions, not verified on MT6575 silicon. No generic IOMMU driver, no page-table/DMA remapping, no other ports touched.
- Audio and GPU NOT implemented. Public GS202 audio driver uses custom Android ioctl; ALSA codec/DAI/routing/amp and DMA ownership are missing. GPU needs SGX-specific kernel glue and matching firmware/userspace; cannot reuse Linux 3.0 binary module. No fake sound/DRM device.
- All nine external modules build against available x86 6.12 headers; target ARM 5.19 build and hardware remain unverified. MUSB integration is exact-source patch plus Kconfig checks in target builder, not locally linked.
- v27 SAFE: same kernel; no experimental modules and no USB/touch/display nodes. New normal image keeps prior SD and LCD support, SD marker/CID gate and no internal MMC. USB log output starts before modules; no interactive root shell over USB. Timeout cannot recover a CPU hung in MMIO.

## v29 integrated builder

- Same v27 pinned upstream, ARM cross-toolchain, staged nine modules, initramfs verifier, SD marker/CID gate, and MTK/Android packer.
- Eight additional ARM built-in driver objects are compiled and checked. New MUSB v29 glue uses the original v27 gate/IRQ/PHY/DT and is selected in DISPLAY, PIO device only; SAFE has no USB node. Existing v27 MUSB glue is retained in source/config for reference, but not bound by the new compatible.
- The v28 EINT and PHY, v28/v29 power, v29 M4U, ALSA and SGX are linked but not instantiated. Avoid overlap with v27 clock controller/DPI and duplicate EINT/PHY, no unsupported clocks/analogue route/PTE flags. No power-off on active clients. GPU identity is not 3D acceleration.
- Hidden Kconfig dependencies selected explicitly; v29 MUSB clock enabled before child registration and DT fwnode propagated.
- Full ARM build must run on Manjaro in Podman; host packaging and regression tests are not ARM/hardware tests.

## v29.1 build hotfix
- User ARM build.log failed only at pd10-musb.c:28: musb_ep_select expands to musb->io.ep_select, while pd10_irq named its pointer m. Rename only that pointer and its uses to musb.
- Compile MUSB object before the full ARM build; no hardware logic or DT changes. Host regression compiles the exact IRQ function with the observed macro and minimal API stubs; it is not an ARM kernel build.

## v29.2 hardware follow-up
Hardware photo v29.1 shows PID1, LCD console and deferred probe for USB PHY,
GT827 and MSDC1, all waiting for 0-0060; previous photo appears to show PMIC
probe error -22. Exact failing operation not legible. Kernel 5.19 DT voltage
constraints enable apply_uV even when min=max, but v29.1 had no voltage setter.
Explicit DT regulator registration (of_node + init_data, no of_match), with
apply_uV=false, decouples supplier binding from consumer voltage requests.
Only the existing board-target voltages may be requested; setter rejects
changes on live/externally controlled rails and verifies readback.
Stock function words at c03075d8/c03075a0/c0307568/c03076f0 identify
status register 04 bits 4/3/2 and register 03 bit 1. No rail-disable operation
added, no new MMIO resources or boot settings changed.
Host module compilation is not ARM compilation or hardware verification.

## v30 — opt-in graphics experiments and native shell

- Retains v29.2 PMIC, SD, LCD, touch, USB, nine staged platform modules, pinning and MTK packing.
- MM2 power/gates added to existing shared clock provider; optional MM2 MMIO only in HOME and SGX DTs. Unknown silicon refuses MM2 power-up. No MM2 power-off or LARB3 context restoration yet.
- New G2D RGB565 copy and constant-alpha blend driver has a private bounded ioctl ABI; only kernel-owned coherent buffers, no user DMA addresses, no direct DMA to framebuffer. G2D M4U translation is not modified: refusal if G2D ports already translated. A timeout quarantines the engine and retains DMA buffers for the remainder of this boot. A bus-level hang is still possible on untested hardware; no CPU fallback can recover a hung bus.
- First privileged request runs 64x64 memory readback tests; COPY and BLEND capabilities are not advertised without pixel verification. Alpha blending tests red over blue with rounding tolerance. The demo uses G2D only if BLEND passed; CPU fallback on missing device, failed test, or rejected job. Transfers incur CPU copies and may be slower than CPU composition: performance not measured.
- HOME: native RGB565 fbdev C renderer, once-per-minute update, anti-aliased bitmap glyphs, day/night clock and three placeholders explicitly marked unconnected/unconfigured. No browser, fake Spotify/calendar data, alarm service, audio, touch menu, Wi-Fi, photo loading or network service. The system clock may be wrong before RTC/NTP; the demo defaults to Polish time zone rules and flags years before 2025.
- SGX: separate DT activates the existing read-only raw core ID/revision probe with additional verified LARB3 clock dependencies. No full PowerVR driver, firmware submission, DRM or hardware rendering. DISPLAY and SAFE contain neither graphics node and never enter the demo.
- HOME enters the demo only after the existing SD diagnostic path completes or reports failure. G2D test evidence appears on the UI footer and RAM/UART log; it is not automatically copied back to the already-unmounted SD. SGX identity is collected with the normal diagnostic snapshot.
- Host compilation of modified clock/G2D/SGX units against 6.12 headers and native renderer tests passed. ARM 5.19 link, actual DTB compilation, recovery size and physical tests remain required and are gated by the Manjaro builder. No image is provided before that build.
