TabletOS Nano PD10 v30.12-unified. One Recovery image, based on a completed v30.11 build.
Run bash Patch-PD10-v30.12-unified-Manjaro.sh. No need to install audio1 or fullport2 separately.
Flash only Recovery (backup first); no flashing by builder. Charge under stock Android.
Boot: G2D HOME with CPU fallback. At first draw, 5-point raw touch calibration; long press skips, 60s idle timeout returns HOME. Long press opens again. Calibration in RAM only; USB log contains calibration points, not password keystrokes.
RTC reset: estimated build/system time explicitly labelled, night mode disabled until manual time. Manual date/time only until reboot; no RTC writes.
After first desktop frame, background worker automatically attempts eMMC/MSDC0 and SDIO/MSDC3, camera IDs and silent audio DMA. Combined USB diagnostics every 5s. No sound output, radio power, WLAN firmware, camera power, V4L2 or SGX changes. G2D and audio share LARB3 read-only status; audio never claims G2D's MMIO resource. Hardware bus hang can still stop the entire SoC; background workers cannot guard against this. No guarantee of all probes completing.
eMMC command allowlist from FullPort2; no data writes, erase or boot-partition access. External SD is always read-only in this image; existing marker/photo workflow unchanged. No charger or new power rail writes. Stock Android remains unchanged by the builder.
Use PD10-USB-capture.sh from output; send a single log covering startup, calibration and probes. Optional ADB inventory scripts are bundled for later; no need to boot separate Recovery images.
