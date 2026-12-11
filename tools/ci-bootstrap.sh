#!/usr/bin/env bash
# Cold build of the exact legacy base needed by v32.4, reused across commits.
set -Eeuo pipefail
root=${MTK_CI_ROOT:-$HOME/.cache/mtk-pd10-ci}
work="$root/base/work"; scripts="$root/scripts"; mkdir -p "$root/base" "$root/logs"
verify() {
 [[ -s "$work/out-v30.11/SHA256SUMS" && -s "$work/linux/Module.symvers" && -s "$work/linux/vmlinux" && -s "$work/rootfs.list" && -s "$work/patch-v30.11/init" && -x "$work/linux/usr/gen_init_cpio" ]] &&
 [[ $(git -C "$work/linux" rev-parse HEAD) == 9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce ]] &&
 cmp "$work/linux/.config" "$work/out-v30.11/kernel.config" &&
 (cd "$work/out-v30.11"; sha256sum -c SHA256SUMS >/dev/null)
}
if [[ -f "$root/base/READY" ]]; then
 verify || { echo 'Invalid restored baseline; change CI cache generation or delete this cache.' >&2; exit 1; }
 echo 'CACHE HIT: completed v30.11 baseline'; exit 0
fi
[[ ! -e "$work" ]] || { echo "Incomplete base present: $work. Preserve its logs before removing it." >&2; exit 1; }
seed=$(mktemp -d "$root/base/seed-XXXXXXXX")
export JOBS=${JOBS:-$(nproc)}
TABLETOS_BUILD_DIR="$seed" bash "$scripts/Build-PD10-v29.2-Manjaro.sh" 2>&1 | tee "$root/logs/bootstrap-v29.2.log"
shopt -s nullglob
fresh=("$seed"/TabletOS-Nano-PD10-v29.2-*)
[[ ${#fresh[@]} == 1 && -d "${fresh[0]}" ]]
mv "${fresh[0]}" "$work"; rmdir "$seed"
# v30.3 accepts v29.3 directly. v30.11 accepts v30.6 directly.
for ver in 29.3 30.3 30.4 30.5 30.6 30.11; do
 bash "$scripts/Patch-PD10-v$ver-Manjaro.sh" "$work" 2>&1 | tee "$root/logs/bootstrap-v$ver.log"
done
verify
printf '%s\n' 'v30.11 verified; pinned 5.19 kernel' > "$root/base/READY"
echo 'PASS: cold baseline ready'
