#!/usr/bin/env bash
# Link the actual media application before any kernel build work.
set -Eeuo pipefail
[[ $# == 2 ]] || { echo 'Usage: build-media.sh SOURCE OUTPUT' >&2; exit 2; }
source=$1; output=$2
prefix=/opt/pd10-mpg123-armhf
jpeg=/usr/lib/arm-linux-gnueabihf/libjpeg.a
png=/usr/lib/arm-linux-gnueabihf/libpng16.a
zlib=/usr/lib/arm-linux-gnueabihf/libz.a
mpg="$prefix/lib/libmpg123.a"
for f in "$jpeg" "$png" "$zlib" "$mpg" "$prefix/include/mpg123.h" "$prefix/include/fmt123.h"; do
 [[ -s "$f" ]] || { echo "Missing static ARM media dependency: $f (rebuild toolchain media-v3)" >&2; exit 1; }
done
for f in "$jpeg" "$png" "$zlib" "$mpg"; do
 arm-linux-gnueabihf-readelf -h "$f" | awk '/Machine:/{n++; if($NF!="ARM") bad=1} END{exit (!n||bad)}'
done
# Direct archive paths avoid accidental selection of host or shared libraries.
# Publish atomically only after the actual ELF is verified.
tmp=$(mktemp "${output}.XXXXXXXX")
trap 'rm -f -- "$tmp"' EXIT
arm-linux-gnueabihf-gcc -DPD10_NATIVE_AUDIO_TEST_VOLUME="${PD10_AUDIO_TEST_VOLUME:-0}" -DPD10_PCM_RATE="${PD10_AUDIO_RATE:-48000}U" -static -Os -s -ffunction-sections -fdata-sections \
 -Wl,--gc-sections -Wall -Wextra -Werror -Wno-misleading-indentation \
 -I"$prefix/include" -I/usr/include/arm-linux-gnueabihf -idirafter /usr/include \
 "$source" "$jpeg" "$mpg" "$png" "$zlib" -lm -pthread -ldl -o "$tmp"
arm-linux-gnueabihf-readelf -h "$tmp" | awk '/Machine:/{n++; if($NF!="ARM")bad=1} END{exit (!n||bad)}'
arm-linux-gnueabihf-readelf -l "$tmp" | awk '/INTERP/{bad=1} END{exit bad}'
arm-linux-gnueabihf-readelf -d "$tmp" | awk '/NEEDED/{bad=1} END{exit bad}'
chmod 0755 "$tmp"; mv -f -- "$tmp" "$output"
echo "PASS: static ARM JPEG/PNG/PPM/MP3 media executable: $output"
