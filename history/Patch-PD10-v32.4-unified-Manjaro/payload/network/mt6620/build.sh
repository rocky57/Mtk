#!/usr/bin/env bash
# Build the actual MT6620 WLAN module, using the exact configured PD10 kernel.
set -Eeuo pipefail
[[ $# == 2 ]] || { echo 'Usage: build.sh KERNEL SOURCE' >&2; exit 2; }
k=$(realpath "$1"); src=$(realpath "$2"); jobs=${JOBS:-4}
[[ "$jobs" =~ ^[1-9][0-9]*$ ]]
[[ -f "$k/Module.symvers" && -f "$src/PD10-PORT-CHANGES.txt" ]]
[[ $(make -s -C "$k" kernelversion) == 5.19* ]]
for opt in ARM MMC NETDEVICES CFG80211 CFG80211_WEXT WEXT_CORE WLAN FW_LOADER NET PACKET INET; do
 grep -qx "CONFIG_${opt}=y" "$k/.config" || { echo "Missing CONFIG_${opt}=y" >&2; exit 1; }
done
# New networking configuration must have been built first: do not use old
# v30.11 Module.symvers, and never permit MODPOST unresolved symbols.
for symbol in cfg80211_scan_done cfg80211_connect_done cfg80211_inform_bss_data sdio_claim_irq request_firmware; do
 grep -qw "$symbol" "$k/Module.symvers" || { echo "Missing real kernel export: $symbol" >&2; exit 1; }
done
# Keep going across independent translation units to collect all remaining
# porting errors in one log; any failure still stops image publication.
make -C "$k" -k -j"$jobs" M="$src" KBUILD_MODPOST_WARN= modules
ko="$src/wlan_mt6620.ko"; test -s "$ko"
arm-linux-gnueabihf-readelf -h "$ko" | grep -Eq 'Machine:.*ARM'
arm-linux-gnueabihf-readelf -p .modinfo "$ko" | grep -F "vermagic=$(make -s -C "$k" kernelrelease) "
arm-linux-gnueabihf-readelf -p .modinfo "$ko" | grep -E 'alias=sdio:.*v037Ad020A'
arm-linux-gnueabihf-nm "$ko" > "$src/pd10-symbols.txt"
if grep -E ' U (mtk_wcn_|wake_lock|set_fs|get_fs|register_early_suspend|unregister_early_suspend)' "$src/pd10-symbols.txt"; then
 echo 'Unexpected legacy dependency; refusing image' >&2; exit 1
fi
for symbol in cfg80211_scan_done cfg80211_connect_done cfg80211_disconnected cfg80211_inform_bss_frame_data sdio_claim_irq sdio_readsb sdio_writesb request_firmware register_netdev; do
 grep -Eq " U ${symbol}$" "$src/pd10-symbols.txt" || { echo "Missing actual WLAN path: $symbol" >&2; exit 1; }
done
# Remove debug sections only. Preserve modinfo, relocations and symbols.
# Never strip the Kbuild target in place; retain its metadata and mtime.
tmp=$(mktemp "$src/../.wlan-module-XXXXXXXX")
trap 'rm -f -- "$tmp"' EXIT
arm-linux-gnueabihf-strip --strip-debug -o "$tmp" "$ko"
if ! cmp -s "$tmp" "$src/../wlan_mt6620.ko"; then install -m 0644 "$tmp" "$src/../wlan_mt6620.ko"; fi
echo 'PASS: compiled ARM 5.19 MT6620 module and checked real dependencies (not a hardware pass)'
