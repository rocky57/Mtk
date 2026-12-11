#!/usr/bin/env bash
# Build the missing armhf static library from Debian's authenticated source.
set -Eeuo pipefail
export LC_ALL=C DEBIAN_FRONTEND=noninteractive
prefix=/opt/pd10-mpg123-armhf
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
# Explicit source entries work with either .list or deb822 binary sources.
printf '%s\n' \
 'deb-src http://deb.debian.org/debian bookworm main' \
 'deb-src http://deb.debian.org/debian bookworm-updates main' \
 'deb-src http://deb.debian.org/debian-security bookworm-security main' \
 > /etc/apt/sources.list.d/pd10-mpg123-source.list
apt-get update -qq
apt-get install -y --no-install-recommends autoconf automake libtool pkg-config
# Match the installed ARM development package, including Debian fixes.
version=$(dpkg-query -W -f='${source:Version}' libmpg123-dev:armhf)
[[ -n "$version" ]]
cd "$work"
apt-get source --download-only "mpg123=$version"
shopt -s nullglob
archives=(mpg123_*.dsc)
[[ ${#archives[@]} == 1 ]]
dpkg-source -x "${archives[0]}" source
cd source
export CC=arm-linux-gnueabihf-gcc AR=arm-linux-gnueabihf-ar RANLIB=arm-linux-gnueabihf-ranlib
export CFLAGS='-Os -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard'
export PKG_CONFIG_LIBDIR=/usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig
./configure --build="$(dpkg-architecture -qDEB_BUILD_GNU_TYPE)" --host=arm-linux-gnueabihf \
 --prefix="$prefix" --disable-shared --enable-static --with-cpu=generic \
 --with-audio=dummy --with-default-audio=dummy --disable-modules
# The 1.31.x autotools build uses this nonrecursive library target.
make -j2 src/libmpg123/libmpg123.la
install -D -m644 src/libmpg123/.libs/libmpg123.a "$prefix/lib/libmpg123.a"
install -D -m644 src/libmpg123/mpg123.h "$prefix/include/mpg123.h"
install -D -m644 src/libmpg123/fmt123.h "$prefix/include/fmt123.h"
install -D -m644 COPYING "$prefix/share/COPYING"
printf '%s\n' "$version" > "$prefix/source-version.txt"
arm-linux-gnueabihf-readelf -h "$prefix/lib/libmpg123.a" | awk '/Machine:/{n++; if($NF!="ARM") bad=1} END{exit (!n||bad)}'
echo "PASS: static ARM mpg123 ($version): $prefix/lib/libmpg123.a"
rm -rf /var/lib/apt/lists/*
