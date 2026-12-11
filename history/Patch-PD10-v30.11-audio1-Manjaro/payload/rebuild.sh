#!/usr/bin/env bash
set -Eeuo pipefail
export LC_ALL=C ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
cd /work
p=/work/patch-v30.11-audio1
base=/work/out-v30.11
jobs=${JOBS:-4}; [[ $jobs =~ ^[1-9][0-9]*$ ]]
[[ $(git -C linux rev-parse HEAD) == 9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce ]]
cmp linux/.config "$base/kernel.config"
for opt in SND SND_PCM PD10_V29_ALSA; do grep -qx "CONFIG_${opt}=y" linux/.config; done
grep -qx 'CONFIG_INITRAMFS_SOURCE="/work/rootfs.list"' linux/.config
[[ -s linux/Module.symvers && -s linux/vmlinux ]]
(cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
python3 "$p/prepare.py" /work > "$p/audio-rootfs.list"
# Compile external test modules, using the existing ARM ABI, no changes to kernel source/config.
make -C linux -j"$jobs" M="$p/module" modules
for mod in clk-mt6575-pd10 pd10-audio-diag; do
 test -s "$p/module/$mod.ko"
 arm-linux-gnueabihf-readelf -h "$p/module/$mod.ko" | grep -Eq 'Machine:.*ARM'
done
[[ $(make -s -C linux kernelrelease) == "$(cat "$base/kernelrelease.txt")" ]]
# Build one independent DTB without editing Kbuild or the existing DTS files.
arm-linux-gnueabihf-gcc -E -nostdinc -I linux/arch/arm/boot/dts -I linux/include -I linux/scripts/dtc/include-prefixes -undef -D__DTS__ -x assembler-with-cpp "$p/audio-test.dts" > "$p/audio-test.pre.dts"
linux/scripts/dtc/dtc -I dts -O dtb -o "$p/audio-test.dtb" "$p/audio-test.pre.dts"
linux/scripts/dtc/dtc -I dtb -O dts -o "$p/audio-test.compiled.dts" "$p/audio-test.dtb"
grep -q 'yecon,pd10-audio-diag' "$p/audio-test.compiled.dts"
grep -q 'pd10.mode=audio-test' "$p/audio-test.compiled.dts"
if grep -Eq 'yecon,pd10-(g2d-v30|sgx-identify-v29|alsa-v29)' "$p/audio-test.compiled.dts"; then echo 'Conflicting graphics/audio device' >&2; exit 1; fi
stage=$(mktemp -d /work/.audio1-out-XXXXXXXX)
backup=$(mktemp /work/.audio1-rootfs-XXXXXXXX)
cp rootfs.list "$backup"
restore() { cp "$backup" rootfs.list; rm -f "$backup"; rm -rf "$stage"; }
trap restore EXIT
cp "$p/audio-rootfs.list" rootfs.list
rm -f linux/usr/initramfs_data.cpio* linux/usr/.initramfs_data.cpio*.cmd
make -C linux -j"$jobs" zImage
python3 "$p/verify.py" /work
cp linux/arch/arm/boot/zImage "$stage/zImage"
cp "$p/audio-test.dtb" "$p/audio-test.compiled.dts" "$stage/"
cp "$p/README-PL.txt" "$p/Capture-PD10-Stock-Audio-Manjaro.sh" "$stage/"
cp "$p/module/"*.ko "$stage/"
cp linux/.config "$stage/kernel.config"
python3 pack-v22.py base-v05.img "$stage/zImage" "$stage/audio-test.dtb" "$stage/recovery-pd10-nano-v30.11-audio1-EXPERIMENTAL.img"
# Restore original initramfs and build artifacts; do not make a new base version.
cp "$backup" rootfs.list
rm -f linux/usr/initramfs_data.cpio* linux/usr/.initramfs_data.cpio*.cmd
make -C linux -j"$jobs" zImage
cmp linux/.config "$base/kernel.config"
(cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
{ echo 'PD10 v30.11-audio1: isolated test, original v30.11 remains base'; echo 'ARM modules compiled and actual initramfs verified.'; echo 'Digital silent DMA probe only. No analogue path, no speaker, no IRQ enabled, no charging changes. Hardware untested.'; arm-linux-gnueabihf-gcc --version | head -n1; } > "$stage/build-report.txt"
(cd "$stage"; sha256sum *.img *.dtb *.dts *.ko zImage kernel.config README-PL.txt Capture-PD10-Stock-Audio-Manjaro.sh build-report.txt > SHA256SUMS; sha256sum -c SHA256SUMS)
dest=/work/out-v30.11-audio1
if [[ -e "$dest" ]]; then mv "$dest" "$(mktemp -d /work/.audio1-previous-XXXXXXXX)/out-v30.11-audio1"; fi
mv "$stage" "$dest"
echo "PASS: $dest; original out-v30.11 verified unchanged"
