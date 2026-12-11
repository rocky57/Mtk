#!/usr/bin/env bash
set -Eeuo pipefail
export DEBIAN_FRONTEND=noninteractive LC_ALL=C ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
cd /work
trap 'rc=$?; echo "FAILED (line $LINENO, rc=$rc). No flashing performed." >&2; exit "$rc"' ERR
JOBS=${JOBS:-4}
[[ "$JOBS" =~ ^[1-9][0-9]*$ ]]
UPSTREAM=https://github.com/arzam16/linux-mt6577.git
REV=9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce
mkdir -p out ramdisk deps
apt-get update -qq
apt-get install -y --no-install-recommends ca-certificates git gcc g++ make bc bison flex libssl-dev libelf-dev python3 xz-utils gzip cpio rsync file binutils gcc-arm-linux-gnueabihf libc6-dev-armhf-cross dpkg-dev
# Use the same distro-provided static ARM BusyBox as the original builder.
dpkg --add-architecture armhf
apt-get update -qq
(cd deps; apt-get download busybox-static:armhf; dpkg-deb -x busybox-static_*_armhf.deb busybox)
BB=$(find deps/busybox -type f -name busybox -print -quit)
[ -n "$BB" ]; cp "$BB" ramdisk/busybox
arm-linux-gnueabihf-readelf -h ramdisk/busybox | grep -Eq 'Machine:.*ARM'
if arm-linux-gnueabihf-readelf -l ramdisk/busybox | grep -q INTERP; then echo 'BusyBox must be static' >&2; exit 1; fi
cat > rootfs.list <<'ROOTFS'
dir /bin 0755 0 0
dir /sbin 0755 0 0
dir /dev 0755 0 0
dir /proc 0555 0 0
dir /sys 0555 0 0
dir /run 0755 0 0
dir /tmp 01777 0 0
dir /mnt 0755 0 0
dir /lib 0755 0 0
dir /lib/pd10 0755 0 0
nod /dev/console 0600 0 0 c 5 1
nod /dev/null 0666 0 0 c 1 3
nod /dev/kmsg 0600 0 0 c 1 11
file /bin/busybox /work/ramdisk/busybox 0755 0 0
file /init /work/init 0755 0 0
file /bin/nano-home /work/ramdisk/nano-home 0755 0 0
ROOTFS
for app in sh ls cat echo dmesg mount umount ps free sleep date uptime uname hexdump top grep find mkdir vi readlink stat head tail df id sync reboot; do printf 'slink /bin/%s busybox 0777 0 0\n' "$app" >>rootfs.list; done
# Compile native framebuffer demo; no browser, GPU firmware or shared libraries.
arm-linux-gnueabihf-gcc -static -Os -s -ffunction-sections -fdata-sections -Wl,--gc-sections -Wall -Wextra -Wno-misleading-indentation home/nano-home.c -o ramdisk/nano-home
arm-linux-gnueabihf-readelf -h ramdisk/nano-home | grep -Eq 'Machine:.*ARM'
if arm-linux-gnueabihf-readelf -l ramdisk/nano-home | grep -q INTERP; then echo 'nano-home must be static' >&2; exit 1; fi
cp ramdisk/nano-home out/nano-home
# Native graphics binary included in all images but launched only by HOME.
git init -q linux
git -C linux remote add origin "$UPSTREAM"
git -C linux fetch --depth=1 origin "$REV"
git -C linux checkout -q --detach FETCH_HEAD
[ "$(git -C linux rev-parse HEAD)" = "$REV" ]
python3 patch_kernel.py linux
bash ports/v28/apply-to-kernel.sh --apply linux
bash ports/v29/apply-to-kernel.sh --apply linux
# All experimental drivers are modules. Their dependencies are built into the kernel.
cat >>linux/drivers/Kconfig <<'KCONFIG'
config PD10_PLATFORM_SUPPORT
    bool "PD10 platform framework support"
    depends on ARCH_MEDIATEK && OF && I2C && REGULATOR && PINCTRL && GPIOLIB && COMMON_CLK && MMC && FB && BACKLIGHT_CLASS_DEVICE
    select REGMAP_I2C
    select PINMUX
    select PINCONF
    select GENERIC_PINCONF
config PD10_PLATFORM
    tristate "Experimental PD10 platform driver modules"
    depends on PD10_PLATFORM_SUPPORT && MODULES
KCONFIG
names=(clk-mt6575-pd10 gpio-mt6575-pd10 i2c-mt6575-pd10 regulator-mt6329-pd10 pd10-msdc-pio pd10-mt6575-display pd10-mt6575-eint pd10-gt827 pd10-mt6575-usb-phy)
paths=(drivers/clk/mediatek drivers/gpio drivers/i2c/busses drivers/regulator drivers/mmc/host drivers/video/fbdev drivers/irqchip drivers/input/touchscreen drivers/phy/mediatek)
for i in "${!names[@]}"; do
 name=${names[i]}; path=${paths[i]}
 cp "$name.c" "linux/$path/"
 printf '\nobj-$(CONFIG_PD10_PLATFORM) += %s.o\n' "$name" >>"linux/$path/Makefile"
done
cd linux
cp additional-files/cfg/kernel-v5.19-rc4.config .config
cfg=scripts/config
for opt in MACH_MT2701 MACH_MT6589 MACH_MT6592 MACH_MT7623 MACH_MT7629 MACH_MT8127 MACH_MT8135 DRM SOUND SND MMC_MTK MTD NET WLAN WIRELESS BT NFC MEDIA_SUPPORT SPI DEBUG_INFO DEBUG_LL EARLY_PRINTK DEBUG_KERNEL KALLSYMS_ALL FTRACE KPROBES BPF_SYSCALL IKCONFIG_PROC SECURITY EFI WERROR ARM_ATAG_DTB_COMPAT CMDLINE_FORCE CMDLINE_EXTEND LOCALVERSION_AUTO KERNEL_GZIP KERNEL_LZO KERNEL_LZMA KERNEL_LZ4 KERNEL_ZSTD INITRAMFS_COMPRESSION_GZIP INITRAMFS_COMPRESSION_NONE INITRAMFS_COMPRESSION_LZO INITRAMFS_COMPRESSION_LZMA INITRAMFS_COMPRESSION_LZ4 INITRAMFS_COMPRESSION_ZSTD; do "$cfg" --disable "$opt"; done
for opt in ARCH_MEDIATEK MACH_MT6577 SMP SMP_ON_UP ARM_APPENDED_DTB ARM_PATCH_PHYS_VIRT AUTO_ZRELADDR AEABI VFP VFPv3 NEON BLK_DEV_INITRD RD_GZIP RD_XZ INITRAMFS_COMPRESSION_XZ DEVTMPFS DEVTMPFS_MOUNT TMPFS PROC_FS SYSFS TTY VT VT_CONSOLE SERIAL_8250 SERIAL_8250_CONSOLE SERIAL_EARLYCON SERIAL_8250_MT6577 SERIAL_OF_PLATFORM FB FB_SIMPLE FRAMEBUFFER_CONSOLE BACKLIGHT_CLASS_DEVICE FONT_8x16 CC_OPTIMIZE_FOR_SIZE KERNEL_XZ PRINTK BLOCK MMC MMC_BLOCK FAT_FS VFAT_FS NLS NLS_CODEPAGE_437 NLS_ISO8859_1 NLS_UTF8 MSDOS_PARTITION PRINTK_TIME KALLSYMS COMMON_CLK COMMON_CLK_MEDIATEK GPIOLIB OF_GPIO I2C REGULATOR PINCTRL MODULES PD10_PLATFORM_SUPPORT PSTORE PSTORE_RAM PSTORE_CONSOLE PSTORE_PMSG DEBUG_FS USB_SUPPORT USB_GADGET USB_MUSB_HDRC USB_MUSB_GADGET USB_MUSB_MEDIATEK MUSB_PIO_ONLY NOP_USB_XCEIV USB_PHY GENERIC_PHY USB_G_SERIAL USB_ROLE_SWITCH INPUT INPUT_EVDEV INPUT_TOUCHSCREEN; do "$cfg" --enable "$opt"; done
"$cfg" --module PD10_PLATFORM
# Enable the new built-in ports in the same v27 kernel build.
for opt in PM MFD_SYSCON SOUND SND PD10_V28_EINT PD10_V28_USB_PHY PD10_V28_POWER PD10_V29_POWER PD10_V29_M4U PD10_V29_ALSA PD10_V29_SGX PD10_V30_G2D USB_MUSB_PD10_V29; do "$cfg" --enable "$opt"; done
# Do not pull unrelated audio drivers into the small recovery image.
for opt in SND_SOC SND_USB_AUDIO SND_SEQUENCER SND_OSSEMUL; do "$cfg" --disable "$opt"; done
# Force gadget-only MUSB and prevent a competing role choice.
"$cfg" --disable USB_MUSB_HOST
"$cfg" --disable USB_MUSB_DUAL_ROLE
"$cfg" --enable USB_MUSB_GADGET
for opt in MODULE_SIG MODULE_FORCE_LOAD MODULE_UNLOAD MODVERSIONS MODULE_COMPRESS_GZIP MODULE_COMPRESS_XZ MODULE_COMPRESS_ZSTD I2C_CHARDEV USB_MUSB_HOST USB_MUSB_DUAL_ROLE USB_INVENTRA_DMA; do "$cfg" --disable "$opt"; done
"$cfg" --set-str INITRAMFS_SOURCE /work/rootfs.list
"$cfg" --set-str LOCALVERSION '-tabletos-nano-pd10-v30'
"$cfg" --set-str CMDLINE ''
"$cfg" --set-val SERIAL_8250_NR_UARTS 4
"$cfg" --set-val SERIAL_8250_RUNTIME_UARTS 4
"$cfg" --set-val LOG_BUF_SHIFT 18
"$cfg" --set-val FAT_DEFAULT_CODEPAGE 437
"$cfg" --set-str FAT_DEFAULT_IOCHARSET iso8859-1
make olddefconfig
for opt in ARCH_MEDIATEK MACH_MT6577 ARM_APPENDED_DTB AUTO_ZRELADDR BLK_DEV_INITRD RD_GZIP DEVTMPFS SERIAL_8250_MT6577 SERIAL_8250_CONSOLE SERIAL_EARLYCON FB_SIMPLE VT VT_CONSOLE FRAMEBUFFER_CONSOLE BACKLIGHT_CLASS_DEVICE FONT_8x16 BLOCK MMC MMC_BLOCK FAT_FS VFAT_FS NLS_CODEPAGE_437 NLS_ISO8859_1 MSDOS_PARTITION COMMON_CLK COMMON_CLK_MEDIATEK GPIOLIB OF_GPIO I2C REGULATOR PINCTRL PINMUX PINCONF GENERIC_PINCONF REGMAP_I2C MODULES PD10_PLATFORM_SUPPORT PSTORE PSTORE_RAM PSTORE_CONSOLE PSTORE_PMSG DEBUG_FS USB_SUPPORT USB_GADGET USB_MUSB_HDRC USB_MUSB_GADGET USB_MUSB_MEDIATEK MUSB_PIO_ONLY NOP_USB_XCEIV USB_PHY GENERIC_PHY USB_G_SERIAL USB_ROLE_SWITCH INPUT INPUT_EVDEV INPUT_TOUCHSCREEN; do
 grep -qx "CONFIG_${opt}=y" .config || { echo "Missing required CONFIG_${opt}=y" >&2; exit 1; }
done
for opt in PM PM_GENERIC_DOMAINS PM_GENERIC_DOMAINS_OF SOUND SND SND_PCM PD10_V28_EINT PD10_V28_USB_PHY PD10_V28_POWER PD10_V29_POWER PD10_V29_M4U PD10_V29_ALSA PD10_V29_SGX PD10_V30_G2D USB_MUSB_PD10_V29; do
 grep -qx "CONFIG_${opt}=y" .config || { echo "Missing required CONFIG_${opt}=y" >&2; exit 1; }
done
grep -q 'ldr.*r0, =0x01600000' arch/arm/boot/compressed/head.S
make -s kernelrelease | tee ../out/kernelrelease.txt
grep -qx 'CONFIG_PD10_PLATFORM=m' .config
# First link module ABI and all nine drivers. Stage the resulting ARM modules
# in the initramfs; final zImage rebuild includes the same ABI and modules.
# Fast target-specific preflight: catch MUSB API errors before full build.
echo "PD10 v30: compiling MUSB ARM preflight"
make -j"$JOBS" drivers/usb/musb/pd10-musb.o drivers/soc/mediatek/pd10-v29/pd10-g2d-v30.o
arm-linux-gnueabihf-readelf -h drivers/usb/musb/pd10-musb.o | grep -Eq 'Machine:.*ARM'
make -j"$JOBS" vmlinux modules
# Assert every new driver was actually compiled for ARM, not just copied.
newobjects=(drivers/soc/mediatek/pd10-v28/pd10-eint-v28.o drivers/soc/mediatek/pd10-v28/pd10-usb-phy-v28.o drivers/soc/mediatek/pd10-v28/pd10-power-v28.o drivers/soc/mediatek/pd10-v29/pd10-power-v29.o drivers/soc/mediatek/pd10-v29/pd10-m4u-v29.o drivers/soc/mediatek/pd10-v29/pd10-alsa-v29.o drivers/soc/mediatek/pd10-v29/pd10-sgx-v29.o drivers/usb/musb/pd10-musb.o)
newobjects+=(drivers/soc/mediatek/pd10-v29/pd10-g2d-v30.o)
: > /work/out/new-driver-objects.txt
for obj in "${newobjects[@]}"; do
 test -s "$obj"
 arm-linux-gnueabihf-readelf -h "$obj" | grep -Eq 'Machine:.*ARM'
 printf 'PASS ARM %s\n' "$obj" >> /work/out/new-driver-objects.txt
done
for i in "${!names[@]}"; do
 name=${names[i]}; ko="${paths[i]}/$name.ko"
 test -s "$ko"
 arm-linux-gnueabihf-readelf -h "$ko" | grep -Eq 'Machine:.*ARM'
 mkdir -p /work/out/modules
 cp "$ko" "/work/ramdisk/$name.ko"
 cp "$ko" /work/out/modules/
 printf 'file /lib/pd10/%s.ko /work/ramdisk/%s.ko 0644 0 0\n' "$name" "$name" >> /work/rootfs.list
done
# Force regeneration of embedded initramfs after inserting modules.
rm -f usr/initramfs_data.cpio* usr/.initramfs_data.cpio*.cmd
make -j"$JOBS" zImage pd10-display.dtb pd10-safe.dtb pd10-home.dtb pd10-sgx.dtb
arm-linux-gnueabihf-nm -n vmlinux > ../out/kernel-symbols.txt
for sym in pd10_m4u_map pd10_m4u_unmap pd10_m4u_port; do
 grep -Eq " [Tt] ${sym}$" ../out/kernel-symbols.txt || { echo "Missing linked symbol $sym" >&2; exit 1; }
done
if ! grep -Eq '^c0008000 [Tt] (_text|stext)$' ../out/kernel-symbols.txt; then echo 'Unexpected kernel link base, no image produced.' >&2; exit 1; fi
# Confirm archive content; no stale module-free initramfs may be published.
python3 /work/verify-initramfs.py usr /work/ramdisk
cd ..
DTC=linux/scripts/dtc/dtc
for variant in display safe home sgx; do
 "$DTC" -I dtb -O dts -o "out/pd10-v30-$variant.compiled.dts" "linux/arch/arm/boot/dts/pd10-$variant.dtb"
 cp "linux/arch/arm/boot/dts/pd10-$variant.dtb" "out/pd10-v30-$variant.dtb"
done
for token in 'yecon,pd10-msdc1-pio' 'yecon,pd10-mt6575-clocks' 'yecon,pd10-mt6575-gpio' 'yecon,pd10-mt6575-i2c2' 'yecon,pd10-mt6329-sd' 'ramoops@1f500000' 'c1230000' 'rodata=off' 'nohlt' 'nohz=off' 'highres=off' 'yecon,pd10-mt6575-display' '0x1fac0000' 'fbcon=map:0' 'console=tty0' 'earlycon=uart8250,mmio32,0xc100c000' 'yecon,pd10-gt827' 'yecon,pd10-mt6575-eint' 'yecon,pd10-musb-v29' 'yecon,pd10-mt6575-usb-phy' 'c2082200'; do grep -q "$token" out/pd10-v30-display.compiled.dts; done
if grep -q 'cpu@1' out/pd10-v30-display.compiled.dts; then echo 'CPU1 still present' >&2; exit 1; fi
grep -q 'pd10.mode=safe' out/pd10-v30-safe.compiled.dts
if grep -q 'yecon,pd10-mt6575-musb' out/pd10-v30-display.compiled.dts; then echo 'Conflicting MUSB compatible' >&2; exit 1; fi
for token in 'yecon,pd10-mm-power-v29' 'yecon,pd10-m4u-v29' 'yecon,pd10-alsa-v29' 'yecon,pd10-sgx-identify-v29' 'yecon,pd10-eint-v28' 'yecon,pd10-usb-phy-v28'; do
 if grep -q "$token" out/pd10-v30-display.compiled.dts; then echo "Unreviewed alternate DT node: $token" >&2; exit 1; fi
done
# Check that only the requested variants can probe these new MM2 blocks.
for variant in display safe; do
 if grep -Eq 'yecon,pd10-g2d-v30|yecon,pd10-sgx-identify-v29|mm2-power' "out/pd10-v30-$variant.compiled.dts"; then echo "Graphics node in baseline $variant" >&2; exit 1; fi
done
grep -q 'yecon,pd10-g2d-v30' out/pd10-v30-home.compiled.dts
grep -q 'pd10.mode=home' out/pd10-v30-home.compiled.dts
grep -q 'yecon,pd10-sgx-identify-v29' out/pd10-v30-sgx.compiled.dts
grep -q 'pd10.mode=sgx' out/pd10-v30-sgx.compiled.dts
if grep -q 'yecon,pd10-sgx-identify-v29' out/pd10-v30-home.compiled.dts || grep -q 'yecon,pd10-g2d-v30' out/pd10-v30-sgx.compiled.dts; then echo 'Graphics experiments are not isolated' >&2; exit 1; fi
cp linux/.config out/kernel.config
cp linux/arch/arm/boot/zImage out/zImage
cp README-PL.txt AUDIT.md SOURCES.txt STOCK-PANEL.txt STOCK-V27.txt PD10-LOG.OK PD10-UART-capture.sh PD10-USB-capture.sh out/
cp ports/v29/README-PL.txt out/PORT-V29.txt
for variant in display safe home sgx; do
 python3 pack-v22.py base-v05.img out/zImage "out/pd10-v30-$variant.dtb" "out/recovery-pd10-nano-v30-$variant-EXPERIMENTAL.img"
done
{
 echo "Upstream $UPSTREAM"; echo "Revision $REV"; cat out/kernelrelease.txt
 echo 'Device: PD10 MT6575; nine staged ARM modules + nine new built-in ARM driver objects; external SD only; PIO at <=1MHz.'
 echo 'Kernel ARM compilation: PASS. Hardware test: NOT PERFORMED.'
 echo 'v30: isolated HOME G2D DMA test and native RGB565 UI; separate SGX identification image; baseline PMIC fixes retained.'
 echo 'v29.2: explicit PMIC registration, guarded voltage selection, stock rail status bits, compact LCD diagnostics; MUSB IRQ fix retained.'
 echo 'Clock source selected by MSDC ECO; 3.3V SD and 3.0V touch selectors requested only by consumers; change denied on live/HW-controlled rail; no eMMC host.'
 echo 'v27 native DPI/SD/GT827/PHY/EINT retained; new v29 MUSB peripheral PIO glue active in DISPLAY.'
 echo 'v28/v29 power/M4U/ALSA/SGX alternate drivers linked but unbound in DISPLAY (SGX identify in separate SGX only): overlapping MMIO, clock/routing/descriptor dependencies not resolved. No full IOMMU, analogue audio, GPU acceleration or host USB.'
 cat out/new-driver-objects.txt
 arm-linux-gnueabihf-gcc --version | sed -n '1p'
 du -h out/*.img
} >out/build-report.txt
(cd out; sha256sum *.img *.dts *.dtb kernel.config kernel-symbols.txt zImage build-report.txt kernelrelease.txt README-PL.txt AUDIT.md SOURCES.txt STOCK-PANEL.txt STOCK-V27.txt PD10-LOG.OK PD10-UART-capture.sh PD10-USB-capture.sh PORT-V29.txt new-driver-objects.txt nano-home modules/*.ko > SHA256SUMS; sha256sum -c SHA256SUMS)
