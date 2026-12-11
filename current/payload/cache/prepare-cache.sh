#!/usr/bin/env bash
# Preserve the original v30.11 tree and use the exact same /work/linux path
# inside the container. Cache identity covers the existing kernel baseline and
# the actual immutable Podman image ID. Never copy with hard links.
set -Eeuo pipefail
[[ $# == 2 ]] || exit 2
work=$1 image_id=$2
base="$work/out-v30.11"
cmp "$work/linux/.config" "$base/kernel.config"
rev=$(git -C "$work/linux" rev-parse HEAD)
[[ "$rev" == 9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce ]]
key=$({ printf '%s\n' 'pd10-v32-cache-v1' "$image_id" "$rev"; sha256sum "$base/kernel.config" "$base/SHA256SUMS"; } | sha256sum); key=${key%% *}
mode=${PD10_IMAGE_MODE:-emmc}
case "$mode" in
 emmc) dir="$work/.pd10-v32-cache-$key" ;;
 recovery) dir="$work/.pd10-recovery-cache-$key" ;;
 *) echo "Unknown PD10_IMAGE_MODE: $mode" >&2; exit 2 ;;
esac
if [[ -d "$dir" ]]; then
 [[ -d "$dir/linux" && -s "$dir/identity" && $(cat "$dir/identity") == "$key" && $(git -C "$dir/linux" rev-parse HEAD) == "$rev" ]] || { echo "Invalid cache: $dir; not deleting it" >&2; exit 1; }
 echo 'CACHE HIT: persistent v32 kernel tree' >&2
else
 tmp=$(mktemp -d "$work/.pd10-v32-seed-XXXXXXXX")
 trap 'rm -rf -- "$tmp"' EXIT
 echo 'CACHE MISS: copying existing kernel tree and object files once (reflink when available)' >&2
 cp -a --reflink=auto -- "$work/linux" "$tmp/linux"
 printf '%s\n' "$key" > "$tmp/identity"
 mv -- "$tmp" "$dir"
 trap - EXIT
fi
# Record baseline for the in-container integrity check; do not touch the base.
cmp -s "$base/kernel.config" "$work/.pd10-v32-baseline.config" || cp "$base/kernel.config" "$work/.pd10-v32-baseline.config"
printf '%s\n' "$dir"
