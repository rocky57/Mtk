#!/usr/bin/env bash
set -Eeuo pipefail
export LC_ALL=C ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
cd /work
trap 'rc=$?; echo "Incremental build failed (line $LINENO, rc=$rc). Previous images unchanged." >&2; exit "$rc"' ERR
JOBS=${JOBS:-4}; [[ "$JOBS" =~ ^[1-9][0-9]*$ ]]
p=/work/patch-v30.6
rev=9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce
[[ $(git -C linux rev-parse HEAD) == "$rev" ]]
cmp linux/.config out-v30.5/kernel.config
cmp linux/.config out/kernel.config
[[ -s linux/vmlinux && -s linux/Module.symvers && -s linux/arch/arm/boot/zImage && -s ramdisk/busybox ]]
grep -qx 'CONFIG_LOCALVERSION="-tabletos-nano-pd10-v29.2"' linux/.config
grep -qx 'CONFIG_INITRAMFS_SOURCE="/work/rootfs.list"' linux/.config
grep -qx 'CONFIG_PD10_PLATFORM=m' linux/.config
grep -qx 'CONFIG_PD10_V29_SGX=y' linux/.config
(cd out-v30.5; sha256sum -c SHA256SUMS >/dev/null)
compiler=$(arm-linux-gnueabihf-gcc --version | sed -n '1p')
if ! grep -Fxq "$compiler" out-v30.5/build-report.txt; then echo 'WARNING: GCC differs; Kbuild may rebuild more objects.'; fi
python3 "$p/prepare.py" apply /work
mkdir -p "$p/ramdisk"
# Compile statically with existing cross toolchain; no new dependencies or downloads.
arm-linux-gnueabihf-gcc -static -Os -s -ffunction-sections -fdata-sections -Wl,--gc-sections -Wall -Wextra -Werror -Wno-misleading-indentation "$p/home/nano-home.c" -o "$p/ramdisk/nano-home.new"
arm-linux-gnueabihf-readelf -h "$p/ramdisk/nano-home.new" | grep -Eq 'Machine:.*ARM'
if arm-linux-gnueabihf-readelf -l "$p/ramdisk/nano-home.new" | grep -q INTERP; then echo 'Renderer not static' >&2; exit 1; fi
if cmp -s "$p/ramdisk/nano-home.new" "$p/ramdisk/nano-home"; then rm "$p/ramdisk/nano-home.new"; else mv "$p/ramdisk/nano-home.new" "$p/ramdisk/nano-home"; fi
names=(clk-mt6575-pd10 gpio-mt6575-pd10 i2c-mt6575-pd10 regulator-mt6329-pd10 pd10-msdc-pio pd10-mt6575-display pd10-mt6575-eint pd10-gt827 pd10-mt6575-usb-phy)
paths=(drivers/clk/mediatek drivers/gpio drivers/i2c/busses drivers/regulator drivers/mmc/host drivers/video/fbdev drivers/irqchip drivers/input/touchscreen drivers/phy/mediatek)
cd linux
release=$(make -s kernelrelease)
[[ "$release" == "$(cat /work/out-v30.5/kernelrelease.txt)" ]]
echo 'Incremental ARM compile: PMIC, MSDC and GPIO preflight'
make -j"$JOBS" drivers/mmc/host/pd10-msdc-pio.o drivers/gpio/gpio-mt6575-pd10.o drivers/regulator/regulator-mt6329-pd10.o
arm-linux-gnueabihf-readelf -h drivers/mmc/host/pd10-msdc-pio.o | grep -Eq 'Machine:.*ARM'
# No make clean, defconfig or source checkout.
make -j"$JOBS" modules
for i in "${!names[@]}"; do
 name=${names[i]}; ko=${paths[i]}/$name.ko
 test -s "$ko"; arm-linux-gnueabihf-readelf -h "$ko" | grep -Eq 'Machine:.*ARM'
 if ! cmp -s "$ko" "$p/ramdisk/$name.ko"; then cp "$ko" "$p/ramdisk/$name.ko"; fi
done
python3 "$p/prepare.py" rootfs /work
rm -f usr/initramfs_data.cpio* usr/.initramfs_data.cpio*.cmd
make -j"$JOBS" zImage pd10-display.dtb pd10-safe.dtb pd10-home-cpu.dtb pd10-home.dtb pd10-sgx.dtb
python3 "$p/verify.py" usr "$p/ramdisk" "$p/init"
arm-linux-gnueabihf-nm -n vmlinux > "$p/kernel-symbols.txt"
grep -Eq '^c0008000 [Tt] (_text|stext)$' "$p/kernel-symbols.txt"
for sym in pd10_m4u_map pd10_m4u_unmap pd10_m4u_port; do grep -Eq " [Tt] ${sym}$" "$p/kernel-symbols.txt"; done
cmp .config /work/out-v30.5/kernel.config
cd /work
# Publish only after all image/size and archive checks pass. Never overwrite v29.3.
dest=/work/out-v30.6
stage=$(mktemp -d /work/.v30.6-out-XXXXXXXX)
trap 'rm -rf -- "$stage"' EXIT
cp linux/arch/arm/boot/zImage "$stage/zImage"
cp linux/.config "$stage/kernel.config"
cp "$p/kernel-symbols.txt" "$stage/kernel-symbols.txt"
cp out-v30.5/kernelrelease.txt "$stage/kernelrelease.txt"
cp PD10-LOG.OK PD10-UART-capture.sh PD10-USB-capture.sh "$stage/"
cp "$p/STOCK-SD-v30.6.txt" "$p/Prepare-PD10-photos.py" "$p/README-PL.txt" "$p/home/GLYPH-LICENSE.txt" "$p/ramdisk/nano-home" "$stage/"
mkdir "$stage/modules"; cp "$p/ramdisk/"*.ko "$stage/modules/"
cp linux/arch/arm/boot/dts/pd10-display.dtb "$stage/pd10-v30.6-display.dtb"
cp linux/arch/arm/boot/dts/pd10-safe.dtb "$stage/pd10-v30.6-safe.dtb"
for v in home-cpu home sgx; do name=$v; [[ $v != home ]] || name=home-g2d; cp "linux/arch/arm/boot/dts/pd10-$v.dtb" "$stage/pd10-v30.6-$name.dtb"; done
DTC=linux/scripts/dtc/dtc
for variant in display safe home-cpu home-g2d sgx; do
 "$DTC" -I dtb -O dts -o "$stage/pd10-v30.6-$variant.compiled.dts" "$stage/pd10-v30.6-$variant.dtb"
 python3 pack-v22.py base-v05.img "$stage/zImage" "$stage/pd10-v30.6-$variant.dtb" "$stage/recovery-pd10-nano-v30.6-$variant-EXPERIMENTAL.img"
done
for v in display safe home-cpu; do
 if grep -Eq 'yecon,pd10-g2d-v30|yecon,pd10-sgx-identify-v29|mm2-power' "$stage/pd10-v30.6-$v.compiled.dts"; then echo "Graphics node in baseline $v" >&2; exit 1; fi
done
grep -q 'sd1-pins' "$stage/pd10-v30.6-display.compiled.dts"
grep -q 'sd1-cd-pin' "$stage/pd10-v30.6-display.compiled.dts"
grep -q 'pd10.mode=home-cpu' "$stage/pd10-v30.6-home-cpu.compiled.dts"
grep -q 'pd10.mode=home-g2d' "$stage/pd10-v30.6-home-g2d.compiled.dts"
grep -q 'yecon,pd10-g2d-v30' "$stage/pd10-v30.6-home-g2d.compiled.dts"
grep -q 'yecon,pd10-sgx-identify-v29' "$stage/pd10-v30.6-sgx.compiled.dts"
if grep -q 'yecon,pd10-sgx-identify-v29' "$stage/pd10-v30.6-home-g2d.compiled.dts" || grep -q 'yecon,pd10-g2d-v30' "$stage/pd10-v30.6-sgx.compiled.dts"; then echo 'Graphics experiments are not isolated' >&2; exit 1; fi
{
 echo 'PD10 v30.6 incremental ARM build on completed v30.5.'
 echo "Revision: $rev; unchanged kernel ABI: $release"
 echo 'SD: stock SW-owned VGP 1.8->3.3V transition, stock active-low CD polling and live status; no changes to clocks/pads.'
 echo 'CPU HOME, isolated G2D and SGX ID variants; SD photos read-only after guarded diagnostics, native touchscreen events.'
 echo 'Hardware tests NOT PERFORMED. No Wi-Fi, RTC, Spotify, Calendar, Chromecast, alarm audio or OpenGL ES claims.'
 echo "$compiler"; du -h "$stage/"*.img
} > "$stage/build-report.txt"
(cd "$stage"; sha256sum *.img *.dtb *.dts zImage kernel.config kernel-symbols.txt kernelrelease.txt build-report.txt PD10-LOG.OK PD10-UART-capture.sh PD10-USB-capture.sh STOCK-SD-v30.6.txt Prepare-PD10-photos.py README-PL.txt GLYPH-LICENSE.txt nano-home modules/*.ko > SHA256SUMS; sha256sum -c SHA256SUMS)
if [[ -e "$dest" ]]; then mv "$dest" "$(mktemp -d /work/.v30.6-previous-XXXXXXXX)/out-v30.6"; fi
mv "$stage" "$dest"
echo "PASS: images in $dest; original out/ and out-v30.5/ unchanged"
