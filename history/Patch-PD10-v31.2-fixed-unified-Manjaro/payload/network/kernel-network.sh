#!/usr/bin/env bash
set -Eeuo pipefail
[[ $# == 1 ]] || exit 2
linux=$1
cfg="$linux/scripts/config"
for opt in NET PACKET UNIX INET IPV6 WIRELESS WLAN CFG80211 CFG80211_WEXT WIRELESS_EXT WEXT_CORE WEXT_PROC WEXT_SPY WEXT_PRIV WEXT_OLD_IOCTL FW_LOADER; do
 "$cfg" --file "$linux/.config" --enable "$opt"
done
"$cfg" --file "$linux/.config" --disable NL80211_TESTMODE
