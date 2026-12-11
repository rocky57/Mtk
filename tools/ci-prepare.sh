#!/usr/bin/env bash
# Stage build wrappers from the public, editable repository. Never execute archive history blindly.
set -Eeuo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
root=${MTK_CI_ROOT:-$HOME/.cache/mtk-pd10-ci}
mkdir -p "$root/scripts"
for name in Build-PD10-v29.2-Manjaro Patch-PD10-v29.3-Manjaro Patch-PD10-v30.3-Manjaro Patch-PD10-v30.4-Manjaro Patch-PD10-v30.5-Manjaro Patch-PD10-v30.6-Manjaro Patch-PD10-v30.11-Manjaro; do
 target="$root/scripts/$name.sh"
 rm -f -- "$target"
 if [[ "$name" == Build-PD10-v29.2-Manjaro ]]; then
  python3 "$repo/tools/prepare-bootstrap.py" "$repo/history/$name" --assets "$repo/build-assets" --output "$target"
 else
  python3 "$repo/tools/repack.py" "history/$name" --public --output "$target"
 fi
 bash -n "$target"
done
target="$root/scripts/Patch-PD10-v32.6-unified-Manjaro.sh"
rm -f -- "$target"
python3 "$repo/tools/repack.py" current --public --output "$target"
bash -n "$target"
