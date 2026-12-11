#!/usr/bin/env bash
set -Eeuo pipefail
export LC_ALL=C ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
cd /work
trap 'rc=$?; echo "Incremental build failed (line $LINENO, rc=$rc). Original out/ unchanged." >&2; exit "$rc"' ERR
JOBS=${JOBS:-4}; [[ "$JOBS" =~ ^[1-9][0-9]*$ ]]
p=/work/patch-v29.3
rev=9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce
[[ $(git -C linux rev-parse HEAD) == "$rev" ]]
cmp linux/.config out/kernel.config
[[ -s linux/vmlinux && -s linux/Module.symvers && -s linux/arch/arm/boot/zImage && -s ramdisk/busybox ]]
grep -qx 'CONFIG_LOCALVERSION="-tabletos-nano-pd10-v29.2"' linux/.config
grep -qx 'CONFIG_INITRAMFS_SOURCE="/work/rootfs.list"' linux/.config
grep -qx 'CONFIG_PD10_PLATFORM=m' linux/.config
(cd out; sha256sum -c SHA256SUMS > /dev/null)
# Warn if a distro update has changed the toolchain: Kbuild then rebuilds affected objects.
compiler=$(arm-linux-gnueabihf-gcc --version | sed -n '1p')
if ! grep -Fxq "$compiler" out/build-report.txt; then echo 'WARNING: GCC differs from original build; Kbuild may rebuild more objects.'; fi
python3 "$p/prepare.py" apply /work
mkdir -p "$p/ramdisk"
names=(clk-mt6575-pd10 gpio-mt6575-pd10 i2c-mt6575-pd10 regulator-mt6329-pd10 pd10-msdc-pio pd10-mt6575-display pd10-mt6575-eint pd10-gt827 pd10-mt6575-usb-phy)
paths=(drivers/clk/mediatek drivers/gpio drivers/i2c/busses drivers/regulator drivers/mmc/host drivers/video/fbdev drivers/irqchip drivers/input/touchscreen drivers/phy/mediatek)
cd linux
# Preserve LOCALVERSION/config and all previous .o/.cmd files. No clone, clean or defconfig.
release=$(make -s kernelrelease)
[[ "$release" == "$(cat /work/out/kernelrelease.txt)" ]]
echo 'Incremental Kbuild: modules (only dirty dependencies rebuilt)'
make -j"$JOBS" modules
for i in "${!names[@]}"; do
 name=${names[i]}; ko=${paths[i]}/$name.ko
 test -s "$ko"
 arm-linux-gnueabihf-readelf -h "$ko" | grep -Eq 'Machine:.*ARM'
 # Preserve timestamps if the binary is unchanged, so retries remain incremental.
 if ! cmp -s "$ko" "$p/ramdisk/$name.ko"; then cp "$ko" "$p/ramdisk/$name.ko"; fi
done
python3 "$p/prepare.py" rootfs /work
# The modules live INSIDE the kernel's initramfs, so a final relink is necessary.
rm -f usr/initramfs_data.cpio* usr/.initramfs_data.cpio*.cmd
make -j"$JOBS" zImage
python3 "$p/verify.py" usr "$p/ramdisk" "$p/init"
arm-linux-gnueabihf-nm -n vmlinux > "$p/kernel-symbols.txt"
grep -Eq '^c0008000 [Tt] (_text|stext)$' "$p/kernel-symbols.txt"
for sym in pd10_m4u_map pd10_m4u_unmap pd10_m4u_port; do grep -Eq " [Tt] ${sym}$" "$p/kernel-symbols.txt"; done
cmp .config /work/out/kernel.config
cd /work
# Publish atomically only after all image/size checks pass. Never overwrite v29.2.
dest=/work/out-v29.3
stage=$(mktemp -d /work/.v29.3-out-XXXXXXXX)
trap 'rm -rf -- "$stage"' EXIT
cp linux/arch/arm/boot/zImage "$stage/zImage"
cp linux/.config "$stage/kernel.config"
cp "$p/kernel-symbols.txt" "$stage/kernel-symbols.txt"
cp out/kernelrelease.txt "$stage/kernelrelease.txt"
cp PD10-LOG.OK PD10-UART-capture.sh PD10-USB-capture.sh "$stage/"
mkdir "$stage/modules"; cp "$p/ramdisk/"*.ko "$stage/modules/"
for variant in display safe; do
 cp "out/pd10-v29.2-$variant.dtb" "$stage/pd10-v29.3-$variant.dtb"
 python3 pack-v22.py base-v05.img "$stage/zImage" "$stage/pd10-v29.3-$variant.dtb" "$stage/recovery-pd10-nano-v29.3-$variant-EXPERIMENTAL.img"
done
{
 echo 'PD10 v29.3 incremental patch on v29.2; ARM build completed.'
 echo "Revision: $rev; unchanged kernel ABI: $release"
 echo 'Changes: VGP2 guarded 2.8->3.0V, SW enable reassertion, MSDC1 source gate ECO>=4, MODE before reset, bounded retry, detailed diagnostics.'
 echo 'DTB, LCD, MUSB and kernel config retained. Hardware tests NOT PERFORMED.'
 echo "$compiler"
 du -h "$stage/"*.img
} > "$stage/build-report.txt"
(cd "$stage"; sha256sum *.img *.dtb zImage kernel.config kernel-symbols.txt kernelrelease.txt build-report.txt PD10-LOG.OK PD10-UART-capture.sh PD10-USB-capture.sh modules/*.ko > SHA256SUMS; sha256sum -c SHA256SUMS)
if [[ -e "$dest" ]]; then mv "$dest" "$(mktemp -d /work/.v29.3-previous-XXXXXXXX)/out-v29.3"; fi
mv "$stage" "$dest"
echo "PASS: images in $dest; original out/ unchanged"
