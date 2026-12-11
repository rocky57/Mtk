#!/usr/bin/env bash
# Fetch a pinned GPL DDK source reference; no code execution or building.
set -Eeuo pipefail
rev=7fc283d1e0b00d51748c824ed7f311609211d8fe
out=${1:-PD10-SGX531-reference}
[[ ! -e "$out" ]] || { echo "Destination already exists: $out" >&2; exit 1; }
repo=$(mktemp -d); trap 'rm -rf -- "$repo"' EXIT
path=mediatek/platform/mt6575/kernel/drivers/gpu/pvr
# Use sparse checkout and verify the actual commit and selected blobs.
git -C "$repo" init -q
git -C "$repo" remote add origin https://github.com/Demeterp/w732_kernel_src.git
git -C "$repo" config core.sparseCheckout true
printf '%s/\n' "$path" > "$repo/.git/info/sparse-checkout"
git -C "$repo" fetch --depth=1 --filter=blob:none origin "$rev"
git -C "$repo" checkout --detach FETCH_HEAD
[[ $(git -C "$repo" rev-parse HEAD) == "$rev" ]]
[[ $(git -C "$repo" hash-object "$path/include4/config_kernel.h") == e4f3b223a10f81e022a626f0cee403ebfd8acb67 ]]
[[ $(git -C "$repo" hash-object "$path/include4/pvrversion.h") == ecca7622cf2e2f63f4e616747cc6e398b6569f9c ]]
[[ $(git -C "$repo" hash-object "$path/services4/system/mt6575/sysconfig.h") == 7943900fcf3e1be3cccec45593838f035d4112af ]]
[[ -f "$repo/$path/COPYING" ]]
mkdir "$out"; cp -a "$repo/$path/." "$out/"
printf '%s\n' "$rev" > "$out/REFERENCE_COMMIT"
echo 'SGX531 reference copied. Old 3.0 DDK; NOT a 5.19-compatible build.'
