#!/bin/bash
# The 5.19 ARM xz_wrap.sh passes CRC32, ARM BCJ and a 32 MiB LZMA2 dictionary.
# Retain the decoder's existing format and dictionary limit. Try stronger
# compression only after the normal compact image exceeds Recovery capacity.
set -Eeuo pipefail
if [[ $# != 3 || $1 != --check=crc32 || $2 != --arm || ( $3 != --lzma2=,dict=32MiB && $3 != --lzma2=dict=32MiB ) ]]; then
 exec xz "$@"
fi
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
cat > "$tmp/Image"
xz --threads=1 --check=crc32 --arm --lzma2=preset=9e,dict=32MiB -c "$tmp/Image" > "$tmp/arm.xz"
xz --threads=1 --check=crc32 --lzma2=preset=9e,dict=32MiB -c "$tmp/Image" > "$tmp/plain.xz"
best="$tmp/arm.xz"
if (( $(stat -c %s "$tmp/plain.xz") < $(stat -c %s "$best") )); then best="$tmp/plain.xz"; fi
printf 'PD10 XZ extreme: ARM BCJ=%s bytes; no BCJ=%s bytes; selected=%s\n' "$(stat -c %s "$tmp/arm.xz")" "$(stat -c %s "$tmp/plain.xz")" "${best##*/}" >&2
xz -dc "$best" | cmp - "$tmp/Image"
cat "$best"
