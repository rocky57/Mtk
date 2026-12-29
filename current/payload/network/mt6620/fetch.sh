#!/usr/bin/env bash
# Fetch a pinned source revision, never an unknown prebuilt kernel module.
set -Eeuo pipefail
umask 077
[[ $# == 1 ]] || exit 2
p=$(realpath "$1"); tools="$p/network/mt6620"
rev=ebc1b2bf704c79438b277c673d411fc6258be6a6
mkdir -p "$p/native"
cache="$p/native/upstream.git"
repo_git() {
 if [[ -d "$cache/.git" || -f "$cache/.git" ]]; then git -C "$cache" "$@"
 else git --git-dir="$cache" "$@"; fi
}
if [[ -n ${PD10_MT6620_SOURCE:-} ]]; then
 cache=$(realpath "$PD10_MT6620_SOURCE")
 repo_git cat-file -e "$rev^{commit}" || { echo 'Source is not the expected pinned MT6620 commit' >&2; exit 1; }
else
 if [[ ! -d "$cache" ]]; then git init --bare "$cache" >/dev/null; fi
 if ! repo_git cat-file -e "$rev^{commit}" 2>/dev/null; then
  repo_git -c protocol.file.allow=never fetch --depth=1 https://github.com/MediaTek-Connectivity/mt6620.git "$rev"
 fi
fi
[[ $(repo_git rev-parse "$rev^{commit}") == "$rev" ]]
tmp=$(mktemp -d "$p/native/.mt6620-XXXXXXXX"); trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/source"
repo_git archive --format=tar "$rev" LICENSE.txt kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan | tar -xf - -C "$tmp/source"
python3 "$tools/port.py" "$tmp/source" "$tmp/wlan-src"
cp "$tmp/source/LICENSE.txt" "$tmp/wlan-src/LICENSE.txt"
# Cache Kbuild objects only for an exact match of the transformed inputs.
(cd "$tmp/wlan-src"; find . -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum) > "$tmp/source.sha256"
if [[ -d "$p/native/wlan-src" ]] && cmp -s "$tmp/source.sha256" "$p/native/wlan-source.sha256" && (cd "$p/native/wlan-src"; sha256sum -c "$tmp/source.sha256" >/dev/null); then
 echo 'CACHE HIT: pinned WLAN sources unchanged; preserving Kbuild objects'
else
 if [[ -d "$p/native/wlan-src" ]]; then mv "$p/native/wlan-src" "$tmp/previous"; fi
 mv "$tmp/wlan-src" "$p/native/wlan-src"
 cp "$tmp/source.sha256" "$p/native/wlan-source.sha256"
 echo 'CACHE MISS: changed WLAN source; regenerate external module once'
fi
printf '%s\n' "$rev" > "$p/native/MT6620-SOURCE-REVISION"
# The per-unit NVRAM contains the owner's device MAC and factory calibration.
# When absent (e.g. after SP Flash Tool Format All), fall back to the stock
# PD10 board-default table extracted from libcustom_nvram.so (stWifiCfgDefault,
# zero MAC so MT6620 retains its embedded eFuse MAC while applying board TX power).
if [[ -n ${PD10_WIFI_NVRAM:-} ]]; then
 nvram=$(realpath "$PD10_WIFI_NVRAM"); [[ -f "$nvram" && -s "$nvram" ]]
 install -m 0600 "$nvram" "$p/native/pd10-wifi-nvram.bin"
elif [[ ${PD10_CAPTURE_NVRAM:-0} == 1 && ! -s "$p/native/pd10-wifi-nvram.bin" ]] && command -v adb >/dev/null; then
 # Stock Android may be connected already for the existing audio capture.
 # Bound read-only attempts, no root escalation if unavailable.
 if timeout 8 adb exec-out cat /data/nvram/APCFG/APRDEB/WIFI > "$tmp/nvram" 2>/dev/null && [[ $(wc -c < "$tmp/nvram") -eq 512 ]]; then
  install -m 0600 "$tmp/nvram" "$p/native/pd10-wifi-nvram.bin"
 fi
fi
if [[ ! -s "$p/native/pd10-wifi-nvram.bin" && -s "$tools/pd10-wifi-nvram-default.bin" ]]; then
 [[ $(wc -c < "$tools/pd10-wifi-nvram-default.bin") -eq 512 ]]
 install -m 0600 "$tools/pd10-wifi-nvram-default.bin" "$p/native/pd10-wifi-nvram.bin"
 echo 'Stock PD10 board-default WLAN NVRAM (stWifiCfgDefault, 512 B, zero MAC -> embedded eFuse MAC) installed.'
elif [[ -s "$p/native/pd10-wifi-nvram.bin" ]]; then
 echo 'Stock WLAN NVRAM retained locally; exact C-structure size validated by driver.'
else
 echo 'No stock WLAN NVRAM captured: vendor firmware calibration will be used if valid; no fake calibration or warning SSIDs.'
fi
