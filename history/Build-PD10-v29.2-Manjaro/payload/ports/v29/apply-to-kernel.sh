#!/usr/bin/env bash
set -Eeuo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
mode=${1:-}; target=${2:-}
[[ "$mode" == --apply || "$mode" == --check || "$mode" == --build-check ]] && [[ -n "$target" ]] || { echo "Usage: $0 --check|--apply|--build-check TREE" >&2; exit 2; }
target=$(cd -- "$target" && pwd -P)
parent="$target/drivers/soc/mediatek"; dest="$parent/pd10-v29"; musb="$target/drivers/usb/musb"
grep -Eq '^VERSION[[:space:]]*=[[:space:]]*5$' "$target/Makefile"
grep -Eq '^PATCHLEVEL[[:space:]]*=[[:space:]]*19$' "$target/Makefile"
for f in "$parent/Kconfig" "$parent/Makefile" "$musb/Kconfig" "$musb/Makefile" "$musb/musb_core.h"; do [[ -f "$f" ]] || { echo "Missing $f" >&2; exit 1; }; done
check() { if [[ -e "$2" ]] && ! cmp -s -- "$1" "$2"; then echo "Modified destination: $2" >&2; exit 1; fi; }
for f in "$here"/drivers/*; do check "$f" "$dest/${f##*/}"; done
check "$here/musb/pd10-musb.c" "$musb/pd10-musb.c"
check "$here/musb/Kconfig.pd10" "$musb/Kconfig.pd10"
if [[ "$mode" == --check ]]; then echo 'PASS: 5.19 tree and no conflicting overlay files'; exit 0; fi
mkdir -p "$dest"
for f in "$here"/drivers/*; do cp -n -- "$f" "$dest/"; done
cp -n -- "$here/musb/pd10-musb.c" "$here/musb/Kconfig.pd10" "$musb/"
add() { grep -Fxq "$2" "$1" || printf '\n%s\n' "$2" >> "$1"; }
add "$parent/Kconfig" 'source "drivers/soc/mediatek/pd10-v29/Kconfig"'
add "$parent/Makefile" 'obj-y += pd10-v29/'
add "$musb/Kconfig" 'source "drivers/usb/musb/Kconfig.pd10"'
add "$musb/Makefile" 'obj-$(CONFIG_USB_MUSB_PD10_V29) += pd10-musb.o'
echo 'Applied v29 sources; no DT/config/flash changes.'
[[ "$mode" == --build-check ]] || exit 0
config=${PD10_CONFIG:-$target/.config}
[[ -f "$config" ]] || { echo 'Set PD10_CONFIG to existing ARM PD10 config.' >&2; exit 2; }
ccprefix=${CROSS_COMPILE:-arm-linux-gnueabihf-}
command -v "${ccprefix}gcc" >/dev/null || { echo "Missing ${ccprefix}gcc; set CROSS_COMPILE." >&2; exit 2; }
out=$(mktemp -d "${TABLETOS_BUILD_DIR:-/tmp}/pd10-v29-arm-XXXXXXXX")
cp "$config" "$out/.config"
"$target/scripts/config" --file "$out/.config" -e OF -e ARCH_MEDIATEK -e PM -e PM_GENERIC_DOMAINS -e PM_GENERIC_DOMAINS_OF -e MFD_SYSCON -e COMMON_CLK -e SND -e SND_PCM -e USB_SUPPORT -e USB_GADGET -e USB_MUSB_HDRC -d USB_MUSB_HOST -d USB_MUSB_DUAL_ROLE -e USB_MUSB_GADGET -e NOP_USB_XCEIV -e GENERIC_PHY -e MUSB_PIO_ONLY -e PD10_V29_POWER -e PD10_V29_M4U -e PD10_V29_ALSA -e PD10_V29_SGX -e USB_MUSB_PD10_V29
# Keep the original .config untouched. This is object compilation only.
kmake=(make -C "$target" O="$out" ARCH=arm CROSS_COMPILE="$ccprefix")
"${kmake[@]}" olddefconfig
for sym in PD10_V29_POWER PD10_V29_M4U PD10_V29_ALSA PD10_V29_SGX USB_MUSB_PD10_V29 MUSB_PIO_ONLY; do grep -qx "CONFIG_${sym}=y" "$out/.config" || { echo "Kconfig did not enable $sym; see $out/.config" >&2; exit 1; }; done
"${kmake[@]}" -j"${JOBS:-4}" drivers/soc/mediatek/pd10-v29/pd10-power-v29.o drivers/soc/mediatek/pd10-v29/pd10-m4u-v29.o drivers/soc/mediatek/pd10-v29/pd10-alsa-v29.o drivers/soc/mediatek/pd10-v29/pd10-sgx-v29.o drivers/usb/musb/pd10-musb.o 2>&1 | tee "$out/build.log"
echo "ARM object compilation complete: $out. Not a complete kernel or recovery image."
