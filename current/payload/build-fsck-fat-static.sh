#!/usr/bin/env bash
# Build static ARMv7 fsck.fat (dosfstools) from Debian Bookworm authenticated source.
set -Eeuo pipefail
export LC_ALL=C DEBIAN_FRONTEND=noninteractive
prefix=${1:-/opt/pd10-tools-armhf}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

cd "$work"
apt-get source --download-only dosfstools
shopt -s nullglob
dscs=(dosfstools_*.dsc)
[[ ${#dscs[@]} == 1 ]]
dpkg-source -x "${dscs[0]}" source
cd source

./configure \
 --host=arm-linux-gnueabihf \
 --without-udev \
 --without-iconv \
 CFLAGS='-Os -march=armv7-a -mfloat-abi=hard' \
 LDFLAGS='-static'

make -j"$(nproc)" -C src fsck.fat
mkdir -p "$prefix/bin"
install -m 0755 src/fsck.fat "$prefix/bin/fsck.fat"
arm-linux-gnueabihf-strip "$prefix/bin/fsck.fat"
arm-linux-gnueabihf-readelf -h "$prefix/bin/fsck.fat" | grep -Eq 'Machine:.*ARM'
if arm-linux-gnueabihf-readelf -l "$prefix/bin/fsck.fat" | grep -q INTERP; then
 echo 'fsck.fat is not statically linked' >&2
 exit 1
fi
echo "PASS: static ARMv7 fsck.fat built at $prefix/bin/fsck.fat"
