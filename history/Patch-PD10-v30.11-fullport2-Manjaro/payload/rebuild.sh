#!/usr/bin/env bash
set -Eeuo pipefail
export LC_ALL=C ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
cd /work
p=/work/patch-v30.11-fullport2
base=/work/out-v30.11
jobs=${JOBS:-4}; [[ $jobs =~ ^[1-9][0-9]*$ ]]
[[ $(git -C linux rev-parse HEAD) == 9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce ]]
cmp linux/.config "$base/kernel.config"
for opt in MMC MMC_BLOCK I2C; do grep -qx "CONFIG_${opt}=y" linux/.config; done
grep -qx 'CONFIG_INITRAMFS_SOURCE="/work/rootfs.list"' linux/.config
[[ -s linux/Module.symvers && -s linux/vmlinux ]]
(cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
python3 "$p/prepare.py" /work > "$p/lab-rootfs.list"
make -C linux -j"$jobs" M="$p/module" modules
for mod in clk-mt6575-pd10 pd10-extra-mmc pd10-camera-id; do
 test -s "$p/module/$mod.ko"
 arm-linux-gnueabihf-readelf -h "$p/module/$mod.ko" | grep -Eq 'Machine:.*ARM'
done
[[ $(make -s -C linux kernelrelease) == "$(cat "$base/kernelrelease.txt")" ]]
for variant in emmc sdio camera; do
 arm-linux-gnueabihf-gcc -E -nostdinc -I linux/arch/arm/boot/dts -I linux/include -I linux/scripts/dtc/include-prefixes -undef -D__DTS__ -x assembler-with-cpp "$p/$variant-test.dts" > "$p/$variant-test.pre.dts"
 linux/scripts/dtc/dtc -I dts -O dtb -o "$p/$variant-test.dtb" "$p/$variant-test.pre.dts"
 linux/scripts/dtc/dtc -I dtb -O dts -o "$p/$variant-test.compiled.dts" "$p/$variant-test.dtb"
 grep -q "pd10.mode=fullport-$variant" "$p/$variant-test.compiled.dts"
 [[ $(grep -Ec 'compatible = "yecon,pd10-(msdc0-emmc-lab|msdc3-sdio-lab|camera-id-lab)"' "$p/$variant-test.compiled.dts") == 1 ]]
 if grep -Eq 'yecon,pd10-(g2d-v30|sgx-identify-v29|alsa-v29|audio-diag)' "$p/$variant-test.compiled.dts"; then echo 'Conflicting device' >&2; exit 1; fi
done
stage=$(mktemp -d /work/.fullport2-out-XXXXXXXX)
backup=$(mktemp /work/.fullport2-rootfs-XXXXXXXX)
cp rootfs.list "$backup"
restore() { cp "$backup" rootfs.list; rm -f "$backup"; rm -rf "$stage"; }
trap restore EXIT
cp "$p/lab-rootfs.list" rootfs.list
rm -f linux/usr/initramfs_data.cpio* linux/usr/.initramfs_data.cpio*.cmd
make -C linux -j"$jobs" zImage
python3 "$p/verify.py" /work
cp linux/arch/arm/boot/zImage "$stage/zImage"
for variant in emmc sdio camera; do
 cp "$p/$variant-test.dtb" "$p/$variant-test.compiled.dts" "$stage/"
 python3 pack-v22.py base-v05.img "$stage/zImage" "$stage/$variant-test.dtb" "$stage/recovery-pd10-nano-v30.11-fullport2-$variant-EXPERIMENTAL.img"
done
cp "$p/README-PL.txt" "$p/STOCK-EVIDENCE.txt" "$p/Capture-PD10-Stock-FullPort.sh" "$stage/"
cp "$p/module/"*.ko "$stage/"
cp linux/.config "$stage/kernel.config"
cp "$backup" rootfs.list
rm -f linux/usr/initramfs_data.cpio* linux/usr/.initramfs_data.cpio*.cmd
make -C linux -j"$jobs" zImage
cmp linux/.config "$base/kernel.config"
(cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
{ echo 'PD10 v30.11-fullport2 isolated test; original v30.11 remains base'; echo 'ARM modules compiled and actual initramfs verified.'; echo 'eMMC legacy read-only, SDIO enumeration only, camera ID only. Hardware untested.'; arm-linux-gnueabihf-gcc --version | head -n1; } > "$stage/build-report.txt"
(cd "$stage"; sha256sum *.img *.dtb *.dts *.ko zImage kernel.config README-PL.txt STOCK-EVIDENCE.txt Capture-PD10-Stock-FullPort.sh build-report.txt > SHA256SUMS; sha256sum -c SHA256SUMS)
dest=/work/out-v30.11-fullport2
if [[ -e "$dest" ]]; then mv "$dest" "$(mktemp -d /work/.fullport2-previous-XXXXXXXX)/out-v30.11-fullport2"; fi
mv "$stage" "$dest"
echo "PASS: $dest; original out-v30.11 verified unchanged"
