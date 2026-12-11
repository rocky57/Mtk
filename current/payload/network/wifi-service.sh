#!/bin/busybox sh
# PD10 native WLAN runtime. Starts only for a real wireless network interface.
# No credentials on disk, no firmware probing or power changes in this worker.
set -u
umask 077
BB=${PD10_BB:-/bin/busybox}
SYS=${PD10_SYS:-/sys}
RUN=${PD10_RUN:-/run/pd10}
CTRL=${PD10_CTRL:-/run/wpa_supplicant}
WPA=${PD10_WPA:-/bin/wpa_supplicant}
CLI=${PD10_CLI:-/bin/wpa_cli}
DHCP=${PD10_DHCP:-/bin/pd10-dhcp-event.sh}
BACKENDS=${PD10_BACKENDS:-/etc/pd10-wpa-backends}
log() { printf '%s\n' "$*" > "$RUN/wlan-status.tmp"; "$BB" mv -f "$RUN/wlan-status.tmp" "$RUN/wlan-status.txt"; }
valid_iface() { case "$1" in ''|lo|.|..|*[!a-zA-Z0-9_.-]*) return 1;; esac; [ "${#1}" -le 15 ]; }
find_wlan() {
    for node in "$SYS"/class/net/*; do
        [ -d "$node" ] || continue
        iface=${node##*/}; valid_iface "$iface" || continue
        [ -d "$node/phy80211" ] || [ -d "$node/wireless" ] || continue
        printf '%s\n' "$iface"; return 0
    done
    return 1
}
backend() {
    if [ -d "$SYS/class/net/$1/phy80211" ]; then
        case "$("$BB" cat "$BACKENDS" 2>/dev/null)" in
            nl80211|nl80211,wext) printf '%s\n' nl80211;;
            *) return 1;;
        esac
    else
        printf '%s\n' wext
    fi
}
# Only this worker runs DHCP on the selected interface. No global process kills.
stop_child() {
    [ -n "$1" ] || return 0
    kill "$1" 2>/dev/null || :
    n=0
    while kill -0 "$1" 2>/dev/null && [ "$n" -lt 3 ]; do "$BB" sleep 1; n=$((n+1)); done
    kill -KILL "$1" 2>/dev/null || :
    wait "$1" 2>/dev/null || :
}
clear_lease() { interface="$iface" "$BB" sh "$DHCP" deconfig >/dev/null 2>&1 || :; }
run_iface() {
    iface=$1; wpid=''; dpid=''; connected=0
    driver=$(backend "$iface") || { log "WLAN $iface: nl80211 backend missing; rebuild WLAN toolchain"; return 1; }
    cleanup() { stop_child "$dpid"; stop_child "$wpid"; clear_lease; "$BB" ip link set dev "$iface" down 2>/dev/null || :; }
    trap 'cleanup; exit 0' INT TERM HUP
    "$BB" ip link set dev "$iface" up || { log 'WLAN link-up failed'; return 1; }
    # Foreground process with a private control socket. Never use -K/-dd.
    "$WPA" -i "$iface" -D "$driver" -c "$RUN/wpa.conf" >/dev/null 2>&1 & wpid=$!
    log "WLAN $iface: service starting"
    while kill -0 "$wpid" 2>/dev/null && [ -d "$SYS/class/net/$iface" ]; do
        state=$("$BB" timeout 4 "$CLI" -p "$CTRL" -i "$iface" status 2>/dev/null | "$BB" sed -n 's/^wpa_state=//p')
        if [ "$state" = COMPLETED ]; then
            if [ "$connected" = 0 ]; then
                connected=1; log "WLAN $iface: associated, requesting DHCP"
            fi
            if [ -z "$dpid" ] || ! kill -0 "$dpid" 2>/dev/null; then
                if [ -n "$dpid" ]; then wait "$dpid" 2>/dev/null || :; fi
                "$BB" udhcpc -f -i "$iface" -s "$DHCP" -t 3 -T 3 -A 10 >/dev/null 2>&1 & dpid=$!
            fi
        elif [ "$connected" = 1 ]; then
            stop_child "$dpid"; dpid=''; clear_lease; connected=0; log "WLAN $iface: disconnected"
        fi
        "$BB" sleep 3
    done
    cleanup; trap - INT TERM HUP
    log "WLAN $iface: service stopped"
}
main() {
    "$BB" mkdir -p "$RUN" "$CTRL" || exit 1
    "$BB" chmod 700 "$RUN" "$CTRL" || exit 1
    [ -x "$WPA" ] && [ -x "$CLI" ] && [ -x "$DHCP" ] || { log 'WLAN service binaries missing'; exit 1; }
    for app in ip ifconfig udhcpc timeout; do
        "$BB" --list | "$BB" grep -qx "$app" || { log "WLAN missing BusyBox applet: $app"; exit 1; }
    done
    printf 'ctrl_interface=%s\nupdate_config=0\nap_scan=1\n' "$CTRL" > "$RUN/wpa.conf" || exit 1
    while :; do
        iface=$(find_wlan) || { log 'WLAN driver not present; waiting'; "$BB" sleep 5; continue; }
        run_iface "$iface" || :
        "$BB" sleep 5
    done
}
[ "${1:-}" = --library ] || main
