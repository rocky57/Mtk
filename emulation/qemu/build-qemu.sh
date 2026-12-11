#!/usr/bin/env bash
# Dedicated checkout + pinned source, never rewrites another QEMU worktree.
set -Eeuo pipefail
here=$(cd "$(dirname "$0")" && pwd -P)
work=${1:?Usage: bash emulation/qemu/build-qemu.sh /path/to/lab-cache}
mkdir -p "$work"
work=$(cd "$work" && pwd -P)
case "$work" in *' '*|*':'*) echo 'QEMU build path cannot contain spaces or colons.' >&2; exit 2;; esac
pin=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["qemu_commit"])' "$here/versions.json")
src="$work/qemu-source"
build="$work/qemu-build"
for tool in git python3 cc c++ make pkg-config ninja; do
 command -v "$tool" >/dev/null || { echo "Missing host dependency: $tool" >&2; exit 1; }
done
pkg-config --exists glib-2.0 || { echo 'Missing libglib2.0-dev.' >&2; exit 1; }
if [[ ! -e "$src" ]]; then
 git init "$src"
 git -C "$src" remote add origin https://github.com/qemu/qemu.git
 git -C "$src" fetch --depth 1 origin "$pin"
 git -C "$src" checkout --detach FETCH_HEAD
fi
[[ $(git -C "$src" rev-parse HEAD) == "$pin" ]] || { echo 'Unexpected QEMU source checkout.' >&2; exit 1; }
# Changes to an older overlay must not silently overwrite another person's work.
# CI restores source/build only for the exact overlay hash. ccache can span revisions.
python3 "$here/install-overlay.py" "$src"
mkdir -p "$build" "$work/out" "$work/logs"
cd "$build"
cc_args=()
if command -v ccache >/dev/null; then
 cc_args+=(--cc='ccache cc' --cxx='ccache c++')
fi
# A missing prototype in r1 truncated get_system_memory()'s 64-bit pointer.
# These ABI-breaking warnings must fail even with QEMU release-mode werror off.
abi_cflags='-Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types'
"$src/configure" --target-list=arm-softmmu --without-default-features \
 --enable-tcg --enable-fdt --disable-docs --disable-werror "${cc_args[@]}" \
 --extra-cflags="$abi_cflags" \
 2>&1 | tee "$work/logs/qemu-configure.log"
ninja -j "${JOBS:-4}" qemu-system-arm 2>&1 | tee "$work/logs/qemu-build.log"
cp qemu-system-arm "$work/out/qemu-system-arm"
"$work/out/qemu-system-arm" -machine help | tee "$work/logs/machines.txt"
python3 - "$work/logs/machines.txt" <<'PY'
from pathlib import Path
import sys
if not any(line.split() and line.split()[0] == 'mt6575-pd10' for line in Path(sys.argv[1]).read_text().splitlines()):
    raise SystemExit('Compiled binary does not contain mt6575-pd10')
PY
printf 'BUILT: %s\n' "$work/out/qemu-system-arm"
