#!/usr/bin/env bash
# Use the same source, driver and toolchain pipeline as eMMC, with a full RAM root.
set -Eeuo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
root=${MTK_CI_ROOT:-$HOME/.cache/mtk-pd10-ci}
work="$root/base/work"; out="$root/recovery-artifact"
mkdir -p "$root/logs"; [[ -s "$root/base/READY" ]]
export JOBS=${JOBS:-$(nproc)} PD10_AUDIO_NATIVE=${PD10_AUDIO_NATIVE:-source} PD10_IMAGE_MODE=recovery
case ${PD10_RECOVERY_PROFILE:-current} in
 current)
  bash "$root/scripts/Patch-PD10-v32.6-unified-Manjaro.sh" "$work" 2>&1 | tee "$root/logs/recovery-build.log"
  src="$work/out-v32.6-recovery"
  img=recovery-pd10-nano-v32.6-home-EXPERIMENTAL.img
  ;;
 baseline)
  # Explicitly selected older image. Never present it as current or silently
  # fall back to it after an oversized current build.
  src="$work/out-v30.11"
  shopt -s nullglob
  img=recovery-pd10-nano-v30.11-home-cpu-EXPERIMENTAL.img
  [[ -s "$src/$img" ]]
  ;;
 *) echo 'Invalid Recovery profile' >&2; exit 2;;
esac
(cd "$src"; sha256sum -c SHA256SUMS)
awk -v file="$img" '$2==file {n++} END{exit(n!=1)}' "$src/SHA256SUMS"
[[ -s "$src/$img" && $(stat -c %s "$src/$img") -le 6291456 ]]
python3 "$repo/tools/verify-recovery.py" "$src/$img" "$repo/history/Build-PD10-v29.2-Manjaro/payload/boot_format.py"
[[ ! -e "$out" ]] || mv "$out" "$(mktemp -d "$root/.previous-recovery-XXXXXXXX")/artifact"
mkdir "$out"
out_img="$img"
if [[ -n "${PD10_BUILD_TAG:-}" ]]; then
 [[ "$PD10_BUILD_TAG" =~ ^[A-Za-z0-9._-]{1,32}$ ]] || { echo "Invalid PD10_BUILD_TAG: $PD10_BUILD_TAG" >&2; exit 2; }
 out_img="${img%.img}-${PD10_BUILD_TAG}.img"
fi
cp "$src/$img" "$out/$out_img"
if [[ ${PD10_RECOVERY_PROFILE:-current} == current ]]; then
 cp "$src/INSTALL-PL.txt" "$src/image-size-report.txt" "$src/audio-arm-build.txt" "$out/"
 if [[ -d "$src/ota" ]]; then
  mkdir -p "$out/ota"
  ota_build="${PD10_BUILD_TAG:-local}"
  ota_runtime=$(tr -d '\r\n' < "$src/ota/runtime-version.txt")
  ota_kernel=$(tr -d '\r\n' < "$src/ota/kernelrelease.txt")
  manifest="$out/ota/pd10-ota-manifest.txt"
  {
   printf 'PD10OTA 1\n'
   printf 'BUILD=%s\n' "$ota_build"
   printf 'RUNTIME=%s\n' "$ota_runtime"
   printf 'KERNEL=%s\n' "$ota_kernel"
   for f in pd10-sgx-probe.ko pd10-sgx-test nano-home nano-net; do
    [[ -f "$src/ota/$f" ]] || continue
    cp "$src/ota/$f" "$out/ota/$f"
    sz=$(stat -c %s "$out/ota/$f")
    sh=$(sha256sum "$out/ota/$f" | awk '{print $1}')
    printf 'FILE %s %s %s\n' "$f" "$sz" "$sh"
   done
   cp "$src/$img" "$out/ota/recovery.img"
   rsz=$(stat -c %s "$out/ota/recovery.img")
   rsh=$(sha256sum "$out/ota/recovery.img" | awk '{print $1}')
   printf 'IMAGE recovery.img %s %s\n' "$rsz" "$rsh"
  } > "$manifest"
 fi
else
 { echo 'UWAGA: wybrany historyczny obraz v30.11, nie v32.6.'; cat "$repo/current/payload/image/INSTALL-RECOVERY-PL.txt" | sed "s/v32.6/v30.11/g; s/recovery-pd10-nano-v30.11-home-EXPERIMENTAL.img/$out_img/g"; } > "$out/INSTALL-PL.txt"
 printf 'Explicit v30.11 baseline image: %s / 6291456 bytes\n' "$(stat -c %s "$src/$img")" > "$out/image-size-report.txt"
fi
(cd "$out"; sha256sum "$out_img" INSTALL-PL.txt image-size-report.txt > SHA256SUMS; if [[ -f audio-arm-build.txt ]]; then sha256sum audio-arm-build.txt >> SHA256SUMS; fi; sha256sum -c SHA256SUMS)
shopt -s nullglob
images=("$out"/*.img); [[ ${#images[@]} == 1 ]]
echo "PASS: one Recovery IMG: $out/$out_img"
