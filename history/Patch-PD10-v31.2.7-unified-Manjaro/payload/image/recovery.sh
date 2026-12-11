#!/bin/bash
# Source from rebuild.sh; use the original pack-v22.py and its strict limit.
# Return 42 *only* for the confirmed 6 MiB overflow; all other errors fatal.
pd10_pack_recovery() {
 local packer=$1 base_image=$2 zimage=$3 dtb=$4 output=$5 report=$6 label=$7
 local result rc actual
 printf 'PD10 size [%s]: zImage=%s DTB=%s; Recovery limit=6291456 bytes\n' "$label" "$(stat -c %s "$zimage")" "$(stat -c %s "$dtb")" | tee -a "$report" || return 1
 rm -f -- "$output" || return 1
 if result=$(python3 "$packer" "$base_image" "$zimage" "$dtb" "$output" 2>&1); then
  printf '%s\n' "$result" | tee -a "$report" || return 1
  [[ -s "$output" ]] || { echo 'Packer did not create an image' >&2; return 1; }
  actual=$(stat -c %s "$output") || return 1
  if (( actual > 6291456 )); then
   rm -f -- "$output"; echo 'Packer returned an oversized image; refusing publication' >&2; return 1
  fi
  printf 'PASS: Recovery=%s/6291456 bytes, free=%s bytes (%s)\n' "$actual" "$((6291456-actual))" "$label" | tee -a "$report" || return 1
  return 0
 else
  rc=$?
  printf '%s\n' "$result" | tee -a "$report" >&2 || return 1
  rm -f -- "$output" || return 1
  if grep -Fqx 'ValueError: recovery partition 6 MiB overflow' <<< "$result"; then return 42; fi
  echo "Unexpected packer failure ($rc); no size fallback or publication" >&2
  return 1
 fi
}
