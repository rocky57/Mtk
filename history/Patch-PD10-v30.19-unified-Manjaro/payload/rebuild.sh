#!/usr/bin/env bash
set -Eeuo pipefail
export LC_ALL=C ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
cd /work
p=/work/patch-v30.19-unified
base=/work/out-v30.11
jobs=${JOBS:-4}; [[ $jobs =~ ^[1-9][0-9]*$ ]]
[[ $(git -C linux rev-parse HEAD) == 9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce ]]
cmp linux/.config "$base/kernel.config"
for opt in MMC MMC_BLOCK I2C; do grep -qx "CONFIG_${opt}=y" linux/.config; done
grep -qx 'CONFIG_INITRAMFS_SOURCE="/work/rootfs.list"' linux/.config
[[ -s linux/Module.symvers && -s linux/vmlinux ]]
(cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
if [[ -s /work/out-v30.12-unified/SHA256SUMS ]]; then (cd /work/out-v30.12-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.13-unified/SHA256SUMS ]]; then (cd /work/out-v30.13-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.14-unified/SHA256SUMS ]]; then (cd /work/out-v30.14-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.15-unified/SHA256SUMS ]]; then (cd /work/out-v30.15-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.16-unified/SHA256SUMS ]]; then (cd /work/out-v30.16-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.17-unified/SHA256SUMS ]]; then (cd /work/out-v30.17-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.18-unified/SHA256SUMS ]]; then (cd /work/out-v30.18-unified; sha256sum -c SHA256SUMS >/dev/null); fi
# Hotfix: verify and link media before modifying the kernel config/rootfs.
bash "$p/build-media.sh" "$p/media/pd10-media.c" "$p/pd10-media"
stage=$(mktemp -d /work/.unified-out-XXXXXXXX)
backup=$(mktemp /work/.unified-rootfs-XXXXXXXX)
config_backup=$(mktemp /work/.unified-config-XXXXXXXX)
cp rootfs.list "$backup"
cp linux/.config "$config_backup"
restore() { cp "$backup" rootfs.list; cp "$config_backup" linux/.config; rm -f "$backup" "$config_backup"; rm -rf "$stage"; }
trap restore EXIT
# Existing g_serial is built-in and monopolizes the UDC. Replace it only in
# this image; CONFIGFS built-ins need no modprobe/udev on the target.
linux/scripts/config --file linux/.config --disable USB_G_SERIAL --enable USB_CONFIGFS --enable USB_CONFIGFS_ACM --enable USB_CONFIGFS_MASS_STORAGE
make -C linux olddefconfig
for opt in USB_CONFIGFS USB_CONFIGFS_ACM USB_CONFIGFS_MASS_STORAGE USB_LIBCOMPOSITE USB_F_ACM USB_F_MASS_STORAGE CONFIGFS_FS; do
 grep -qx "CONFIG_${opt}=y" linux/.config || { echo "Missing CONFIG_${opt}=y" >&2; exit 1; }
done
grep -qx '# CONFIG_USB_G_SERIAL is not set' linux/.config
[[ $(make -s -C linux kernelrelease) == "$(cat "$base/kernelrelease.txt")" ]]
make -C linux -j"$jobs" prepare modules_prepare
python3 "$p/prepare.py" /work > "$p/unified-rootfs.list"
arm-linux-gnueabihf-gcc -DNANO_BUILD_EPOCH="$(date +%s)" -static -Os -s -ffunction-sections -fdata-sections -Wl,--gc-sections -Wall -Wextra -Werror -Wno-misleading-indentation "$p/home/nano-home.c" -o "$p/nano-home"
arm-linux-gnueabihf-readelf -h "$p/nano-home" | grep -Eq 'Machine:.*ARM'
if arm-linux-gnueabihf-readelf -l "$p/nano-home" | grep -q INTERP; then echo 'Renderer not static' >&2; exit 1; fi
make -C linux -j"$jobs" M="$p/module" modules
for mod in clk-mt6575-pd10 pd10-extra-mmc pd10-camera-id pd10-audio-diag pd10-gt827 i2c-mt6575-pd10 pd10-aux-i2c pd10-mt6620-hif; do
 test -s "$p/module/$mod.ko"
 arm-linux-gnueabihf-readelf -h "$p/module/$mod.ko" | grep -Eq 'Machine:.*ARM'
done
[[ $(make -s -C linux kernelrelease) == "$(cat "$base/kernelrelease.txt")" ]]
arm-linux-gnueabihf-gcc -E -nostdinc -I linux/arch/arm/boot/dts -I linux/include -I linux/scripts/dtc/include-prefixes -undef -D__DTS__ -x assembler-with-cpp "$p/unified.dts" > "$p/unified.pre.dts"
linux/scripts/dtc/dtc -I dts -O dtb -o "$p/unified.dtb" "$p/unified.pre.dts"
linux/scripts/dtc/dtc -I dtb -O dts -o "$p/unified.compiled.dts" "$p/unified.dtb"
for compat in g2d-v30 msdc0-emmc-lab msdc3-sdio-lab camera-id-lab audio-diag; do grep -q "yecon,pd10-$compat" "$p/unified.compiled.dts"; done
if grep -q 'yecon,pd10-sgx-identify-v29' "$p/unified.compiled.dts"; then echo 'SGX prohibited in unified build' >&2; exit 1; fi
grep -q 'pd10.mode=home-g2d' "$p/unified.compiled.dts"
cp "$p/unified-rootfs.list" rootfs.list
rm -f linux/usr/initramfs_data.cpio* linux/usr/.initramfs_data.cpio*.cmd
make -C linux -j"$jobs" zImage
python3 "$p/verify.py" /work
cp linux/arch/arm/boot/zImage "$stage/zImage"
cp "$p/unified.dtb" "$p/unified.compiled.dts" "$stage/"
python3 pack-v22.py base-v05.img "$stage/zImage" "$stage/unified.dtb" "$stage/recovery-pd10-nano-v30.19-unified-home-EXPERIMENTAL.img"
cp "$p/README-PL.txt" "$p/STOCK-EVIDENCE.txt" "$p/PD10-USB-capture.sh" "$p/Prepare-PD10-photos.py" "$p/"Capture-PD10-Stock-*.sh "$stage/"
cp "$p/module/"*.ko "$stage/"
cp "$p/nano-home" "$p/pd10-media" "$stage/"
# Retain the user's extracted firmware in the build output only; no upload,
# no old binary kernel modules, and no new bytes in the Recovery ramdisk.
(cd "$p/stock-firmware"; sha256sum -c SHA256SUMS)
mkdir "$stage/firmware-mt6620"
cp "$p/stock-firmware/"* "$stage/firmware-mt6620/"
cp linux/.config "$stage/kernel.config"
cp "$backup" rootfs.list
cp "$config_backup" linux/.config
make -C linux olddefconfig
rm -f linux/usr/initramfs_data.cpio* linux/usr/.initramfs_data.cpio*.cmd
make -C linux -j"$jobs" zImage
cmp linux/.config "$base/kernel.config"
(cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
if [[ -s /work/out-v30.12-unified/SHA256SUMS ]]; then (cd /work/out-v30.12-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.13-unified/SHA256SUMS ]]; then (cd /work/out-v30.13-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.14-unified/SHA256SUMS ]]; then (cd /work/out-v30.14-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.15-unified/SHA256SUMS ]]; then (cd /work/out-v30.15-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.16-unified/SHA256SUMS ]]; then (cd /work/out-v30.16-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.17-unified/SHA256SUMS ]]; then (cd /work/out-v30.17-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.18-unified/SHA256SUMS ]]; then (cd /work/out-v30.18-unified; sha256sum -c SHA256SUMS >/dev/null); fi
{ echo 'PD10 v30.19-unified one image; original v30.11 remains base'; echo 'ARM modules compiled and actual initramfs verified.'; echo 'G2D HOME, raw GT827 calibration, read-only eMMC, exclusive PC SD RW for marked card, JPEG/MP3 decoder and optional ALSA PCM player; MT6620 SDIO function/ownership test only, no firmware start or WLAN driver; independent early USB gadget, conservative v30.16 GPIO/SD and charger reads, camera ID and silent audio DMA. Hardware untested.'; arm-linux-gnueabihf-gcc --version | head -n1; } > "$stage/build-report.txt"
(cd "$stage"; sha256sum *.img *.dtb *.dts *.ko zImage kernel.config README-PL.txt STOCK-EVIDENCE.txt *.sh Prepare-PD10-photos.py nano-home pd10-media build-report.txt firmware-mt6620/* > SHA256SUMS; sha256sum -c SHA256SUMS)
dest=/work/out-v30.19-unified
if [[ -e "$dest" ]]; then mv "$dest" "$(mktemp -d /work/.unified-previous-XXXXXXXX)/out-v30.19-unified"; fi
mv "$stage" "$dest"
echo "PASS: $dest; original out-v30.11 verified unchanged"
