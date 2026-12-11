TabletOS Nano PD10 v30.11-fullport1 - experimental hardware bring-up, not a new base release.
Run from an existing completed v30.11 build. Reuses Podman and kernel ABI/config, builds 3 external modules and 3 DTBs, repacks initramfs and restores normal rootfs and zImage. No full clean build. No flashing by script.
Use only Recovery partition, not BOOT/ANDROID/EMMC boot region. Original Android is not modified by the builder. Keep backups. Do not mount internal flash. Charge under stock Android before tests.
Three isolated images:
- emmc: MSDC0 legacy 1-bit read-only PIO (up to 1 MHz, one block). MMC core CID/CSD/EXT_CSD enumeration and user-area reads only. Request policy rejects data writes, erase, vendor commands, boot partition access and permanent configuration. Only limited volatile EXT_CSD switches allowed. No direct GPIO or voltage changes; assumes stock bootloader power/mux. Linux may list boot block nodes; access to these is prohibited by request policy. No filesystems mounted.
- sdio: MSDC3 PIO SDIO enumeration, read CCCR/CIS/function IDs if available; restricted volatile CCCR/FBR configuration only, no function enable, IRQ, CMD53 writes, firmware or combo power-on. Not a Wi-Fi/Bluetooth driver. Radio may be off after bootloader.
- camera: I2C1 chip ID read transactions for OV2659/OV7675. No sensor rails, reset, MCLK, ISP, DMA, stream-on or V4L2 capture. NACK if unpowered is expected. Both sensor probes use actual stock addresses, but sensors not yet independently verified.
JPEG/VDEC/SGX/Bluetooth: stock evidence and pinned source references included. Full implementations are still missing. No unsafe SGX retry. Normal HOME and previous audio test unchanged. No charger changes.
Capture-PD10-Stock-FullPort.sh: optional read-only ADB inventory of stock modules, firmware filenames, SDIO IDs and platform devices. No user-data dump.
Host tests: compiled 3 modules against 6.12 headers and command-policy tests; target ARM build and hardware tests required.
