#!/usr/bin/env bash
set -Eeuo pipefail
root=${MTK_CI_ROOT:-$HOME/.cache/mtk-pd10-ci}
work="$root/base/work"; mkdir -p "$root/logs"
export JOBS=${JOBS:-$(nproc)} PD10_AUDIO_NATIVE=${PD10_AUDIO_NATIVE:-source}
[[ -s "$root/base/READY" ]]
# Standard wrapper: same in-container /work paths and isolated Kbuild cache.
bash "$root/scripts/Patch-PD10-v32.6-unified-Manjaro.sh" "$work" 2>&1 | tee "$root/logs/v32.6-build.log"
out="$work/out-v32.6-unified"
(cd "$out"; sha256sum -c SHA256SUMS)
[[ $(stat -c %s "$out/system-pd10-nano-v32.6.img") -eq 536870912 && $(stat -c %s "$out/boot-pd10-nano-v32.6-EXPERIMENTAL.img") -le 6291456 ]]
if [[ -n "${PD10_BUILD_TAG:-}" ]]; then
 [[ "$PD10_BUILD_TAG" =~ ^[A-Za-z0-9._-]{1,32}$ ]] || { echo "Invalid PD10_BUILD_TAG: $PD10_BUILD_TAG" >&2; exit 2; }
 boot_new="boot-pd10-nano-v32.6-EXPERIMENTAL-${PD10_BUILD_TAG}.img"
 sys_new="system-pd10-nano-v32.6-${PD10_BUILD_TAG}.img"
 mv "$out/boot-pd10-nano-v32.6-EXPERIMENTAL.img" "$out/$boot_new"
 mv "$out/system-pd10-nano-v32.6.img" "$out/$sys_new"
 sed -i "s|\([ *]\)boot-pd10-nano-v32\.6-EXPERIMENTAL\.img$|\1$boot_new|; s|\([ *]\)system-pd10-nano-v32\.6\.img$|\1$sys_new|" "$out/SHA256SUMS"
 (cd "$out"; sha256sum -c SHA256SUMS)
fi
echo "PASS: verified image pair: $out"
