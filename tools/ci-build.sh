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
echo "PASS: verified image pair: $out"
