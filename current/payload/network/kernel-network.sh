#!/usr/bin/env bash
set -Eeuo pipefail
# WLAN is inside if NETDEVICES in Linux 5.19 drivers/net/Kconfig.
# WEXT_CORE is selected by CFG80211_WEXT; hidden WEXT_PRIV/WEXT_SPY
# cannot be enabled directly through scripts/config. The STA port does
# not register vendor private WEXT handlers.
required=(NET NETDEVICES PACKET UNIX INET IPV6 WIRELESS WLAN CFG80211 CFG80211_WEXT WEXT_CORE FW_LOADER)
bt_enable=${PD10_BT_ENABLE:-0}
[[ "$bt_enable" == 0 || "$bt_enable" == 1 ]] || { echo 'PD10_BT_ENABLE must be 0 or 1' >&2; exit 2; }
if [[ "$bt_enable" == 1 ]]; then required+=(BT BT_BREDR BT_LE BT_HCIVHCI); fi
if [[ $# == 2 && $1 == --check ]]; then
 linux=$2; missing=0
 for opt in "${required[@]}"; do
  if ! grep -qx "CONFIG_${opt}=y" "$linux/.config"; then
   printf 'Missing WLAN infrastructure CONFIG_%s=y (actual: ' "$opt" >&2
   { grep -E "^(CONFIG_${opt}=|# CONFIG_${opt} is not set$)" "$linux/.config" || echo absent; } | tr '\n' ' ' >&2
   printf ')\n' >&2; missing=1
  fi
 done
 (( missing == 0 )) || exit 1
 echo 'PASS: actual kernel .config retains NETDEVICES, WLAN, cfg80211 and WEXT core'
 exit 0
fi
[[ $# == 1 ]] || { echo 'Usage: kernel-network.sh [--check] KERNEL' >&2; exit 2; }
linux=$1
cfg="$linux/scripts/config"
config_file=${PD10_CONFIG_FILE:-$linux/.config}
for opt in NET NETDEVICES PACKET UNIX INET IPV6 WIRELESS WLAN CFG80211 CFG80211_WEXT FW_LOADER; do
 "$cfg" --file "$config_file" --enable "$opt"
done
# The userspace bridge forwards actual MT6620 H4 records through Linux VHCI.
# No USB/UART BT protocol driver is enabled: STP owns this UART exclusively.
if [[ "$bt_enable" == 1 ]]; then
 for opt in BT BT_BREDR BT_LE BT_HCIVHCI; do "$cfg" --file "$config_file" --enable "$opt"; done
else
 "$cfg" --file "$config_file" --disable BT_HCIVHCI
fi
# Built-in CFG80211 cannot depend on modular RFKILL. Preserve n or y;
# only promote an existing m to y if present in the base configuration.
if grep -qx 'CONFIG_RFKILL=m' "$config_file"; then
 "$cfg" --file "$config_file" --enable RFKILL
fi
"$cfg" --file "$config_file" --disable NL80211_TESTMODE
