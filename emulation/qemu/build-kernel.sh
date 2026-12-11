#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Required host packages on Ubuntu 24.04:
# git build-essential gcc-arm-linux-gnueabihf libc6-dev-armhf-cross
# bc bison flex libssl-dev libelf-dev python3
set -Eeuo pipefail
LAB=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
OUTROOT=${1:?Usage: build-kernel.sh OUTROOT}
mkdir -p -- "$OUTROOT"
OUTROOT=$(cd -- "$OUTROOT" && pwd)
export ARCH=arm CROSS_COMPILE=${CROSS_COMPILE:-arm-linux-gnueabihf-}
export LC_ALL=C
JOBS=${JOBS:-4}
[[ "$JOBS" =~ ^[1-9][0-9]*$ ]] || { echo 'JOBS must be positive' >&2; exit 2; }
REV=9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce
SOURCE="$OUTROOT/source"
BUILD="$OUTROOT/build"
OUT="$OUTROOT/out"
for tool in git make python3 "${CROSS_COMPILE}gcc"; do command -v "$tool" >/dev/null; done
make_options=("ARCH=arm" "CROSS_COMPILE=$CROSS_COMPILE")
if command -v ccache >/dev/null; then
    # Kbuild receives compiler commands as single make arguments. Do not
    # replace the caller's CC or other global build environment variables.
    make_options+=("CC=ccache ${CROSS_COMPILE}gcc" "HOSTCC=ccache cc")
fi
if [[ ! -e "$SOURCE" ]]; then
    mkdir "$SOURCE"
    git -C "$SOURCE" init -q
    git -C "$SOURCE" remote add origin https://github.com/arzam16/linux-mt6577.git
    git -C "$SOURCE" fetch --depth=1 origin "$REV"
    git -C "$SOURCE" checkout --detach FETCH_HEAD
    printf '%s\n' "$REV" > "$SOURCE/.pd10-qemu-source"
fi
[[ -f "$SOURCE/.pd10-qemu-source" ]] || { echo 'Refusing to edit a kernel tree not created by this script' >&2; exit 2; }
[[ "$(cat "$SOURCE/.pd10-qemu-source")" = "$REV" ]]
[[ "$(git -C "$SOURCE" rev-parse HEAD)" = "$REV" ]]
mkdir -p "$BUILD" "$OUT" "$OUTROOT/ramdisk"
python3 "$LAB/guest/prepare-kernel.py" "$SOURCE" "$OUT/inputs.json"
"${CROSS_COMPILE}gcc" -static -O2 -Wall -Wextra -Werror -march=armv7-a \
    -mfpu=vfpv3-d16 -mfloat-abi=hard "$LAB/guest/init.c" -o "$OUTROOT/ramdisk/init"
# Check the binary itself, not just its filename or an empty readelf pipe.
python3 - "$OUTROOT/ramdisk/init" <<'PY'
from pathlib import Path
import struct,sys
b=Path(sys.argv[1]).read_bytes()
if len(b)<52 or b[:6]!=b'\x7fELF\x01\x01' or struct.unpack_from('<H',b,18)[0]!=40:
    raise SystemExit('PID1 must be an ELF32 little-endian ARM executable')
off=struct.unpack_from('<I',b,28)[0]
ents,count=struct.unpack_from('<HH',b,42)
if ents<32 or off+ents*count>len(b): raise SystemExit('Invalid ELF program table')
if any(struct.unpack_from('<I',b,off+i*ents)[0]==3 for i in range(count)):
    raise SystemExit('PID1 contains PT_INTERP; a static binary is required')
PY
# gen_init_cpio expects whitespace-separated paths. Refuse ambiguous paths.
[[ "$OUTROOT" != *[[:space:]]* ]] || { echo 'OUTROOT must not contain whitespace' >&2; exit 2; }
cat > "$OUTROOT/rootfs.list" <<EOF
dir /dev 0755 0 0
dir /proc 0555 0 0
dir /sys 0555 0 0
nod /dev/console 0600 0 0 c 5 1
nod /dev/kmsg 0600 0 0 c 1 11
nod /dev/null 0666 0 0 c 1 3
file /init $OUTROOT/ramdisk/init 0755 0 0
EOF
cp "$SOURCE/additional-files/cfg/kernel-v5.19-rc4.config" "$BUILD/.config"
CFG="$SOURCE/scripts/config"
for opt in MACH_MT2701 MACH_MT6589 MACH_MT6592 MACH_MT7623 MACH_MT7629 MACH_MT8127 MACH_MT8135 \
    ARM_APPENDED_DTB ARM_ATAG_DTB_COMPAT ARM_ARCH_TIMER CMDLINE_FORCE CMDLINE_EXTEND LOCALVERSION_AUTO \
    KERNEL_XZ KERNEL_LZO KERNEL_LZMA KERNEL_LZ4 KERNEL_ZSTD \
    INITRAMFS_COMPRESSION_XZ INITRAMFS_COMPRESSION_LZO INITRAMFS_COMPRESSION_LZMA \
    INITRAMFS_COMPRESSION_LZ4 INITRAMFS_COMPRESSION_ZSTD \
    DEBUG_INFO DEBUG_LL EARLY_PRINTK DEBUG_KERNEL WERROR FTRACE KPROBES \
    DRM FB SOUND SND USB_SUPPORT MTD NET WLAN WIRELESS BT NFC MEDIA_SUPPORT SPI \
    MMC_MTK I2C WATCHDOG CPU_IDLE CPU_FREQ CACHE_L2X0 MODULES SECURITY EFI \
    ANDROID BPF_SYSCALL IKCONFIG_PROC NVMEM MTK_EFUSE; do
    "$CFG" --file "$BUILD/.config" --disable "$opt"
done
for opt in ARCH_MEDIATEK MACH_MT6577 SMP SMP_ON_UP ARM_PATCH_PHYS_VIRT AUTO_ZRELADDR \
    AEABI VFP VFPv3 NEON BLK_DEV_INITRD RD_GZIP INITRAMFS_COMPRESSION_GZIP \
    KERNEL_GZIP DEVTMPFS DEVTMPFS_MOUNT TMPFS PROC_FS SYSFS TTY PRINTK \
    SERIAL_8250 SERIAL_8250_CONSOLE SERIAL_EARLYCON SERIAL_8250_MT6577 SERIAL_OF_PLATFORM \
    CC_OPTIMIZE_FOR_SIZE BLOCK MMC MMC_BLOCK PRINTK_TIME KALLSYMS COMMON_CLK \
    REGULATOR REGULATOR_FIXED_VOLTAGE GPIOLIB OF_GPIO BINFMT_ELF; do
    "$CFG" --file "$BUILD/.config" --enable "$opt"
done
"$CFG" --file "$BUILD/.config" --set-str INITRAMFS_SOURCE "$OUTROOT/rootfs.list"
"$CFG" --file "$BUILD/.config" --set-str LOCALVERSION '-pd10-qemu-lab'
"$CFG" --file "$BUILD/.config" --set-str CMDLINE ''
"$CFG" --file "$BUILD/.config" --set-val SERIAL_8250_NR_UARTS 4
"$CFG" --file "$BUILD/.config" --set-val SERIAL_8250_RUNTIME_UARTS 4
"$CFG" --file "$BUILD/.config" --set-val LOG_BUF_SHIFT 18
make -C "$SOURCE" O="$BUILD" "${make_options[@]}" olddefconfig
for opt in ARCH_MEDIATEK MACH_MT6577 ARM_GIC MTK_TIMER AUTO_ZRELADDR ARM_PATCH_PHYS_VIRT \
    BLK_DEV_INITRD DEVTMPFS PROC_FS SYSFS SERIAL_8250_MT6577 SERIAL_8250_CONSOLE \
    SERIAL_EARLYCON MMC MMC_BLOCK REGULATOR_FIXED_VOLTAGE GPIOLIB OF_GPIO VFP BINFMT_ELF; do
    grep -qx "CONFIG_${opt}=y" "$BUILD/.config" || { echo "Missing $opt" >&2; exit 1; }
done
grep -qx '# CONFIG_ARM_APPENDED_DTB is not set' "$BUILD/.config"
make -C "$SOURCE" O="$BUILD" "${make_options[@]}" -j"$JOBS" zImage pd10-qemu.dtb
cp "$BUILD/arch/arm/boot/zImage" "$OUT/zImage"
cp "$BUILD/arch/arm/boot/dts/pd10-qemu.dtb" "$OUT/pd10-qemu.dtb"
cp "$BUILD/vmlinux" "$OUT/vmlinux"
cp "$BUILD/.config" "$OUT/kernel.config"
"${CROSS_COMPILE}nm" "$BUILD/vmlinux" > "$OUT/kernel-symbols.txt"
# These objects must be linked, rather than merely present in the source.
test -s "$BUILD/drivers/mmc/host/pd10-extra-mmc.o"
test -s "$BUILD/drivers/mmc/host/pd10-msdc-pio.o"
test -s "$BUILD/drivers/mmc/host/pd10-qemu-gpio.o"
test -s "$BUILD/drivers/mmc/host/pd10-qemu-sdio.o"
grep -q ' pd10_probe$' "$OUT/kernel-symbols.txt"
python3 - "$OUT" <<'PY'
from pathlib import Path
import hashlib,json,sys
p=Path(sys.argv[1]); report=json.loads((p/'inputs.json').read_text())
report.update(build='compiled', boot='not run by build-kernel.sh',
    scope='laboratory DT, fixed clocks/supplies/software GPIO, unchanged PIO drivers, synthetic MT6620 SDIO transport, no RF/SGX',
    artifacts_sha256={n:hashlib.sha256((p/n).read_bytes()).hexdigest()
        for n in ('zImage','pd10-qemu.dtb','vmlinux','kernel.config')})
(p/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
PY
printf 'Guest build complete: %s\n' "$OUT"
