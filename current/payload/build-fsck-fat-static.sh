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

export PKG_CONFIG_LIBDIR=/usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig
./configure \
 --build="$(dpkg-architecture -qDEB_BUILD_GNU_TYPE)" \
 --host=arm-linux-gnueabihf \
 --without-iconv \
 CFLAGS='-Os -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard' \
 LDFLAGS='-static' || { tail -n 60 config.log >&2; exit 1; }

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
