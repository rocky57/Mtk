#!/usr/bin/env bash
set -Eeuo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
mode=${1:-}; target=${2:-}
[[ "$mode" == --apply || "$mode" == --check ]] && [[ -n "$target" ]] || { echo "Usage: $0 --check|--apply /path/to/linux-5.19" >&2; exit 2; }
target=$(cd -- "$target" && pwd -P)
parent="$target/drivers/soc/mediatek"
grep -Eq '^VERSION[[:space:]]*=[[:space:]]*5$' "$target/Makefile"
grep -Eq '^PATCHLEVEL[[:space:]]*=[[:space:]]*19$' "$target/Makefile"
[[ -f "$parent/Kconfig" && -f "$parent/Makefile" ]]
dest="$parent/pd10-v28"
for f in "$here"/drivers/*; do
  name=${f##*/}
  if [[ -e "$dest/$name" ]] && ! cmp -s "$f" "$dest/$name"; then
    echo "Refusing to overwrite modified $dest/$name" >&2; exit 1
  fi
done
if [[ "$mode" == --check ]]; then echo 'PASS: expected kernel version and no conflicting overlay files'; exit 0; fi
mkdir -p "$dest"
for f in "$here"/drivers/*; do cp -n -- "$f" "$dest/"; done
kline='source "drivers/soc/mediatek/pd10-v28/Kconfig"'
mline='obj-y += pd10-v28/'
grep -Fxq "$kline" "$parent/Kconfig" || printf '\n%s\n' "$kline" >> "$parent/Kconfig"
grep -Fxq "$mline" "$parent/Makefile" || printf '\n%s\n' "$mline" >> "$parent/Makefile"
echo "Overlay added to $dest. Existing drivers, DT, config and flash unchanged."
