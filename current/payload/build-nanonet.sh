#!/usr/bin/env bash
set -Eeuo pipefail
[[ $# == 1 ]] || { echo 'Usage: build-nanonet.sh OUTPUT' >&2; exit 2; }
p=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
tmp=$(mktemp "$1.XXXXXXXX"); trap 'rm -f -- "$tmp"' EXIT
for a in mbedtls mbedx509 mbedcrypto; do
 lib=/usr/lib/arm-linux-gnueabihf/lib$a.a
 [[ -s "$lib" ]] || { echo "Missing static ARM dependency: $lib" >&2; exit 1; }
 arm-linux-gnueabihf-readelf -h "$lib" | awk '/Machine:/{n++;if($NF!="ARM")bad=1} END{exit (!n||bad)}'
done
arm-linux-gnueabihf-gcc -DNANO_MBEDTLS -std=c99 -static -Os -s -ffunction-sections -fdata-sections -Wl,--gc-sections -Wall -Wextra -Werror -Wno-misleading-indentation -I/usr/include/arm-linux-gnueabihf -idirafter /usr/include "$p/nanonet/nano-net.c" -lmbedtls -lmbedx509 -lmbedcrypto -pthread -o "$tmp"
arm-linux-gnueabihf-readelf -h "$tmp" | grep -Eq 'Machine:.*ARM'
arm-linux-gnueabihf-readelf -l "$tmp" | awk '/INTERP/{bad=1} END{exit bad}'
arm-linux-gnueabihf-readelf -d "$tmp" | awk '/NEEDED/{bad=1} END{exit bad}'
chmod 0755 "$tmp"; mv -f -- "$tmp" "$1"
echo "PASS: static ARM Nano Home network service: $1"
