# Mtk — TabletOS Nano / PD10 (MT6575)

Experimental Linux 5.19 ARMv7 port for the PD10 `yecon75_tb_ics` tablet.
This repository is independent of rocky57/TabletOS (Lenovo etc.).

## Build

Two independent Actions workflows run on pushes to `main` and can be run manually:

| Workflow | Flash artifact |
| --- | --- |
| **PD10 eMMC (BOOTIMG + SYSTEM)** | `boot-pd10-nano-v32.4-EXPERIMENTAL.img` + `system-pd10-nano-v32.4.img` |
| **PD10 Recovery (one IMG)** | `recovery-pd10-nano-v32.4-home-EXPERIMENTAL.img` (one self-contained RAM image) |

The Recovery workflow embeds the full verified runtime and retains the old
RAM-root PID1. It does not need SYSTEM and leaves internal eMMC write access
disabled. The original MTK RECOVERY packer verifies the header and enforces
6 MiB. The full current build may still exceed that physical limit; such a
build fails rather than publishing an oversized image or silently removing
features. For a rescue image choose **Run workflow → profile: baseline**
to explicitly build/reuse the older v30.11 HOME CPU image (not current drivers).
Recovery's flash artifact contains only one IMG; checksums/instructions are
uploaded separately. GitHub Actions downloads artifacts as ZIP containers.

The first cold run builds the pinned v29.2 → v29.3 → v30.3 → v30.4 → v30.5
→ v30.6 → v30.11 baseline. Both workflows share the original toolchain,
media/WLAN toolchains and immutable baseline cache. The current kernel tree,
external modules and vendor source have separate incremental caches for eMMC
and Recovery. Cache keys account for inputs and source revisions, with
restore-prefixes for previous compatible builds. Partial compilation is
reusable after packaging failures. No rebuilding v30.11 after target builds.
Changes to the old baseline or toolchain, GitHub cache eviction/size limits,
or first-time runs can still require a cold build. The shared concurrency
group prevents simultaneous expensive bootstrap runs; a newer push can replace
a pending run. No flashing is automated.

The current editable payload is `current/payload/`; `current/wrapper.sh.in`
contains the host builder and `current/snapshot.json` the asset manifest.
The ordinary build of the latest v32.4.3 wrapper produces **v32.4** images;
`--repair-boot` is the separately tested offline v32.4.3 repair for an existing
verified image pair (default v32.2; use PD10_REPAIR_VERSION=32.4 for v32.4).

On Manjaro, to regenerate the self-contained patch from the public sources:

```bash
python3 tools/repack.py current --public
bash dist/Patch-PD10-v32.4.3-unified-Manjaro.sh --self-test
bash dist/Patch-PD10-v32.4.3-unified-Manjaro.sh /path/to/completed-v30.11-build
```

A full cold build uses the same scripts as CI, as a regular user with Podman,
Python, GCC, squashfs-tools and e2fsprogs installed:

```bash
bash tools/ci-prepare.sh
bash tools/ci-images.sh
bash tools/ci-bootstrap.sh
bash tools/ci-build.sh
# Or build one self-contained recovery image using the same baseline:
bash tools/ci-recovery.sh
```

The eMMC Actions artifact contains BOOTIMG (<=6 MiB) and SYSTEM (512 MiB),
manifest, checksums, kernel config, diagnostics and build report. Recovery
uses the original RECOVERY header and a single IMG <=6 MiB. Do not use Format All;
keep original Recovery. Follow the generated INSTALL-PL.txt, verify whether
SP Flash Tool uses linear or EMMC_USER-relative offsets, and verify readback.

## Repository structure

- `current/`: editable latest source and wrapper template.
- `history/`: extracted source snapshots and wrappers, not fabricated Git commits.
- `ports-archive/`: source-only copies of available earlier port archives.
- `build-assets/`: exact non-personal build inputs with provenance and hashes.
- `tools/`: deterministic wrapper repack, CI bootstrap and cache integration.
- `docs/`: project rules, source inventory, board map and status.

To reconstruct a historical standalone script with all original local evidence,
use `python3 tools/repack.py history/<snapshot> --assets /path/to/private/assets`.
The companion backup retains original scripts, additional binary inputs, logs
and evidence. Raw diagnostics and factory/device-specific calibration are not
committed automatically. Original historical snapshots are not modified; current
Kconfig regression test was updated for the existing v32.4 isolated config path,
and the shared builder now supports `PD10_IMAGE_MODE=recovery`.

Local Recovery build on Manjaro: `PD10_IMAGE_MODE=recovery bash dist/Patch-PD10-v32.4.3-unified-Manjaro.sh /path/to/completed-v30.11-build`.

## Known limitations — NOT a certified release

v32.2 ARM compiled and was packaged, but real normal boot stopped at SYSTEM
mount. v32.4.3 attempts a BOOT-only embedded-initramfs correction without
rebuilding ARM; its hardware result remains unknown. eMMC write support,
faster clocks, USB high-speed and WLAN association are experimental. Native
speaker output, continuous Bluetooth HCI/STP, GPU/IOMMU, cameras, hardware
multimedia codecs and power management remain incomplete. CI does not emulate
or validate physical MT6575 hardware. CI uses diagnostic-only audio rather than
inventing or exposing a stock audio profile.

Pinned upstream kernel: arzam16/linux-mt6577
`9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce`.
Pinned MT6620 vendor source: MediaTek-Connectivity/mt6620
`ebc1b2bf704c79438b277c673d411fc6258be6a6`.
The full upstream trees are fetched at those revisions; they are not duplicated
in Git. Retain the source-specific license notices; see build-assets/README.md.

## Import and licensing

The companion ZIP preserves original wrappers, older ports and diagnostic logs
in a separate `private/` directory. Only `repo/` is pushed by the Termux script.
The public build assets are a previously generated v05 template and five
stock MT6620 firmware/config files necessary for the current autonomous
build; no device-specific NVRAM or calibration is included. Redistribution
rights for these stock firmware files have not been independently established.
Verify rights before publishing. See `build-assets/README.md`.

This initial CI integration was locally checked for shell syntax, YAML
structure, wrapper reconstruction, cache separation, MTK header and artifact
routing. No actual fresh GitHub-hosted ARM build or hardware boot was run here.
