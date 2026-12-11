#!/usr/bin/env bash
# Complete only the filesystem packaging of an already verified ARM candidate.
set -Eeuo pipefail
[[ $# == 3 ]] || { echo 'Usage: publish.sh WORK VERSION LOG' >&2; exit 2; }
work=$1 version=$2 log=$3
case "$version" in 32.2|32.3|32.4|32.5) ;; *) exit 2;; esac
p=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
candidate="$work/out-v$version-candidate"; dest="$work/out-v$version-unified"
boot="boot-pd10-nano-v$version-EXPERIMENTAL.img"; system="system-pd10-nano-v$version.img"
[[ -s "$candidate/SHA256SUMS" && -s "$candidate/$boot" && -s "$candidate/system-rootfs.cpio" && -s "$candidate/system-id.txt" ]]
# Check that the manifest really covers the immutable candidate inputs.
for name in "$boot" system-rootfs.cpio system-id.txt; do
 awk -v file="$name" '$2==file {n++} END{exit(n!=1)}' "$candidate/SHA256SUMS"
done
(cd "$candidate"; sha256sum -c SHA256SUMS)
if awk -v file="$system" '$2==file {n++} END{exit(n!=1)}' "$candidate/SHA256SUMS" && awk '$2=="FLASH-LAYOUT.tsv" {n++} END{exit(n!=1)}' "$candidate/SHA256SUMS"; then
 echo 'PASS: existing complete image pair verified; skipping repack'
else
 echo "[PD10] Completing SYSTEM from existing v$version ARM candidate (no compiler)"
 if ! python3 "$p/emmc/make-system.py" "$candidate" "$version" 2>&1 | tee -a "$log"; then
  echo "SYSTEM packing failed; candidate kept: $candidate. No final images published." >&2
  exit 1
 fi
 # Rewrite atomically, making the packaging step safe to repeat.
 (cd "$candidate"; awk -v file="$system" '$2!=file && $2!="FLASH-LAYOUT.tsv"' SHA256SUMS > SHA256SUMS.new; sha256sum "$system" FLASH-LAYOUT.tsv >> SHA256SUMS.new; sha256sum -c SHA256SUMS.new; mv -f SHA256SUMS.new SHA256SUMS)
fi
shopt -s nullglob
images=("$candidate"/*.img)
[[ ${#images[@]} == 2 && -s "$candidate/$boot" && -s "$candidate/$system" && $(stat -c %s "$candidate/$system") == 536870912 && $(stat -c %s "$candidate/$boot") -le 6291456 ]]
previous_dest=''
if [[ -e "$dest" ]]; then
 previous_dest="$(mktemp -d "$work/.unified-previous-XXXXXXXX")/out-v$version-unified"
 mv "$dest" "$previous_dest"
fi
if ! mv "$candidate" "$dest"; then
 if [[ -n "$previous_dest" ]]; then mv "$previous_dest" "$dest"; fi
 exit 1
fi
(cd "$dest"; sha256sum -c SHA256SUMS)
echo "UNIFIED: $dest"
echo "  $system (ANDROID, flash first)"
echo "  $boot (BOOTIMG, flash second)"
echo '  FLASH-LAYOUT.tsv and INSTALL-PL.txt (verify addressing before flashing)'
cat "$dest/FLASH-LAYOUT.tsv"
echo "PASS: v$version image pair; no tablet hardware test. Keep original Recovery."
