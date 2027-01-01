#!/usr/bin/env bash
# Runs inside the Debian Bookworm ARM cross-toolchain container.
set -euo pipefail

out=${1:?Pass an output directory}
rev=${2:?Pass the GitHub OTA build tag}
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
payload=$root/current/payload
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

arm-linux-gnueabihf-gcc -DNANO_BUILD_EPOCH="$(date +%s)" \
 -Os -s -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-rpath,/lib/pd10-mesa \
 -Wall -Wextra -Werror -Wno-misleading-indentation \
 "$payload/home/nano-home.c" -ldl -o "$work/nano-home"

sed -e "s/^c = .*/c = ['ccache', 'arm-linux-gnueabihf-gcc']/" \
    -e "s/^cpp = .*/cpp = ['ccache', 'arm-linux-gnueabihf-g++']/" \
    "$payload/mesa/cross-armhf.ini" > "$work/cross.ini"
export CCACHE_BASEDIR=/tmp CCACHE_NOHASHDIR=1
PD10_FETCH_POWERVR_SGX=1 PD10_MESA_SRC="$work/source" PD10_MESA_CROSS_FILE="$work/cross.ini" \
 bash "$payload/mesa/build-mesa.sh" "$work/mesa"
ccache -s

for elf in "$work/nano-home" "$work/mesa/lib/sgx_dri.so"; do
 arm-linux-gnueabihf-readelf -h "$elf" > "$work/elf.txt"
 grep -Eq 'Machine:.*ARM' "$work/elf.txt"
 grep -Eq 'Flags:.*hard-float ABI' "$work/elf.txt"
done

test "$(sed -n 's/^MESA_DRIVER=//p' "$work/mesa/mesa-build-info.txt")" = sgx
runtime=$(tr -d '\r\n' < "$payload/runtime-version")
python3 "$root/tools/publish-smb-ota.py" --dest "$out" --build "$rev" --runtime "$runtime" \
 --file "$work/mesa/lib/sgx_dri.so" --file "$work/nano-home"
