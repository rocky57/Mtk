#!/bin/busybox sh
# PD10 native WLAN runtime. Starts only for a real wireless network interface.
# Credentials are persistent only on a verified writable eMMC overlay.
# No firmware probing or power changes in this worker.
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
NET_CACHE=${PD10_NET_CACHE:-/run/pd10-net}
sanitize_wpa_networks() {
    "$BB" awk '
    BEGIN { in_net = 0; nets = 0; has_ssid = 0; buf = "" }
    {
        line = $0
        sub(/\r$/, "", line)
        sub(/^[ \t]+/, "", line)
        sub(/[ \t]+$/, "", line)
        if (line == "" || substr(line, 1, 1) == "#") next
        if (!in_net) {
            if (line == "network={" && nets < 8) { in_net = 1; has_ssid = 0; buf = "" }
            next
        }
        if (line == "}") {
            if (has_ssid && buf != "") {
                print "network={"
                printf "%s", buf
                print "}"
                nets++
            }
            in_net = 0; has_ssid = 0; buf = ""
            next
        }
        if ((line ~ /^ssid=[0-9a-fA-F]+$/ && length(line) >= 7 && length(line) <= 69 && (length(line) - 5) % 2 == 0) ||
            (line ~ /^ssid="[ -~]+"$/ && length(line) >= 8 && length(line) <= 39)) {
            has_ssid = 1; buf = buf "\t" line "\n"
        } else if ((line ~ /^psk=[0-9a-fA-F]+$/ && length(line) == 68) ||
                   (line ~ /^psk="[ -~]+"$/ && length(line) >= 14 && length(line) <= 69) ||
                   line ~ /^key_mgmt=(NONE|WPA-PSK)$/ ||
                   line ~ /^scan_ssid=[01]$/ ||
                   (line ~ /^priority=[0-9]+$/ && length(line) <= 13) ||
                   line ~ /^disabled=[01]$/ ||
                   line ~ /^proto=(WPA|RSN|WPA RSN|RSN WPA)$/ ||
                   line ~ /^pairwise=(CCMP|TKIP|CCMP TKIP|TKIP CCMP)$/ ||
                   line ~ /^group=(CCMP|TKIP|CCMP TKIP|TKIP CCMP)$/) {
            buf = buf "\t" line "\n"
        }
    }'
}
import_sd_wpa() {
    local src="$NET_CACHE/pd10-wpa.conf" sz blocks mode tmp
    [ -f "$src" ] && [ ! -L "$src" ] || return 1
    sz=$("$BB" head -c 8193 "$src" 2>/dev/null | "$BB" awk '{n += length($0) + 1} END {print n + 0}') || return 1
    case "$sz" in ''|*[!0-9]*) return 1;; esac
    [ "$sz" -gt 0 ] && [ "$sz" -le 8192 ] || return 1
    if "$BB" grep -q '^network={' "$WPA_CONFIG" 2>/dev/null; then
        return 0
    fi
    blocks=$(sanitize_wpa_networks < "$src") || return 1
    [ -n "$blocks" ] || return 1
    mode=ram
    [ "$WPA_CONFIG" = "$RUN/wpa.conf" ] || mode=rw
    tmp="$WPA_CONFIG.sd.$$"
    (umask 077; set -C; { config_content "$mode"; printf '%s\n' "$blocks"; } > "$tmp") || { "$BB" rm -f "$tmp"; return 1; }
    if ! "$BB" chmod 600 "$tmp" || ! "$BB" mv -f "$tmp" "$WPA_CONFIG"; then
        "$BB" rm -f "$tmp"; return 1
    fi
    return 0
}
config_content() {
    if [ "${1:-${PD10_EMMC_STATE:-ram}}" = rw ]; then
        update=1
    else
        update=0
    fi
    printf 'ctrl_interface=%s\nap_scan=1\nupdate_config=%s\n' "$CTRL" "$update"
}
# Keep a broken persistent profile intact for recovery; never overwrite it
# silently and never prevent a fresh connection using a RAM-only profile.
profile_mode() {
    printf '%s\n' "$1" > "$RUN/.wlan-profile-mode.$$" &&
        "$BB" mv -f "$RUN/.wlan-profile-mode.$$" "$RUN/wlan-profile-mode.txt"
}
prepare_ram_config() {
    WPA_CONFIG=$RUN/wpa.conf
    tmp="$WPA_CONFIG.$$"
    (umask 077; set -C; config_content ram > "$tmp") || return 1
    if ! "$BB" chmod 600 "$tmp" || ! "$BB" mv -f "$tmp" "$WPA_CONFIG"; then
        "$BB" rm -f "$tmp"; return 1
    fi
    profile_mode ram
}
prepare_persistent_config() {
    WPA_CONFIG=${PD10_WPA_CONFIG:-/etc/pd10-wpa.conf}
    if [ -e "$WPA_CONFIG" ] || [ -L "$WPA_CONFIG" ]; then
        [ -f "$WPA_CONFIG" ] && [ ! -L "$WPA_CONFIG" ] || return 1
        "$BB" chmod 600 "$WPA_CONFIG" || return 1
        "$BB" grep -Fxq "ctrl_interface=$CTRL" "$WPA_CONFIG" &&
            "$BB" grep -Fxq 'update_config=1' "$WPA_CONFIG" || return 1
    else
        tmp="$WPA_CONFIG.$$"
        (umask 077; set -C; config_content rw > "$tmp") || return 1
        if ! "$BB" chmod 600 "$tmp" || ! "$BB" mv -f "$tmp" "$WPA_CONFIG"; then
            "$BB" rm -f "$tmp"; return 1
        fi
    fi
    profile_mode persistent
}
prepare_config() {
    if [ "${PD10_EMMC_STATE:-ram}" = rw ]; then
        if prepare_persistent_config; then return 0; fi
        log 'WLAN persistent profile unavailable; using RAM-only configuration'
        record 'event=persistent-config-fallback reason=invalid-or-unwritable'
    fi
    prepare_ram_config
}
log() { printf '%s\n' "$*" > "$RUN/wlan-status.worker.$$.tmp"; "$BB" mv -f "$RUN/wlan-status.worker.$$.tmp" "$RUN/wlan-status.txt"; }
uptime_seconds() {
    read -r up rest < /proc/uptime || up=0
    printf '%s\n' "${up%%.*}"
}
record() {
    # One writer; bounded history survives subsequent attempts and USB exports.
    "$BB" tail -n 127 "$RUN/wlan-events.txt" > "$RUN/wlan-events.$$.tmp" 2>/dev/null || :
    printf 'WLAN_EVENT uptime=%s %s\n' "$(uptime_seconds)" "$*" >> "$RUN/wlan-events.$$.tmp"
    "$BB" mv -f "$RUN/wlan-events.$$.tmp" "$RUN/wlan-events.txt"
}
remember_failure() {
    [ -f "$RUN/wlan-first-failure.txt" ] || printf 'WLAN_FAILURE %s\n' "$*" > "$RUN/wlan-first-failure.txt"
}
sanitize_wpa() {
    # Read a pipe, never a raw log file. Default verbosity only (no -d/-K).
    # Keep useful startup diagnostics without exporting network identifiers or
    # credentials. Unknown output is deliberately omitted, not passed through.
    # Continue draining after the cap so logging cannot block the daemon.
    exec "$BB" awk -v iface="$1" '
    {
        line=$0; sub(/\r$/, "", line); gsub(/[[:cntrl:]]/, "?", line)
        if (substr(line, 1, length(iface)+2) == iface ": ")
            line=substr(line, length(iface)+3)
        lower=tolower(line)
        if (match(line, /CTRL-EVENT-[A-Z0-9-]+/))
            line=substr(line, RSTART, RLENGTH) " (details omitted)"
        else if (lower ~ /ssid|psk|password|passphrase|identity|wep_key|private_key|hexdump|key material|key data/)
            line="WPA sensitive diagnostic omitted"
        else if (line ~ /^(nl80211:|wpa_supplicant|Successfully initialized|Failed |Could not |Line [0-9]+:|rfkill:|l2_packet|random:|ioctl\[|socket\[|bind\[|CTRL:|ctrl_iface)/ ||
                 line ~ /: (not found|Permission denied|Exec format error)$/) {
            gsub(/[[:xdigit:]][[:xdigit:]]:[[:xdigit:]][[:xdigit:]]:[[:xdigit:]][[:xdigit:]]:[[:xdigit:]][[:xdigit:]]:[[:xdigit:]][[:xdigit:]]:[[:xdigit:]][[:xdigit:]]/, "[MAC]", line)
            gsub(/"[^"]*"/, "[quoted value]", line)
            gsub(/\047[^\047]*\047/, "[quoted value]", line)
        } else line="WPA unclassified diagnostic omitted"
        if (NR <= 128) { print substr(line, 1, 512); fflush() }
        else if (NR == 129) { print "WPA diagnostic limit reached; remaining output omitted"; fflush() }
    }'
}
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
    child_exit=0
    [ -n "$1" ] || return 0
    if kill -0 "$1" 2>/dev/null; then kill "$1" 2>/dev/null || :; fi
    n=0
    while kill -0 "$1" 2>/dev/null && [ "$n" -lt 3 ]; do "$BB" sleep 1; n=$((n+1)); done
    if kill -0 "$1" 2>/dev/null; then kill -KILL "$1" 2>/dev/null || :; fi
    wait "$1" 2>/dev/null; child_exit=$?
    return 0
}
clear_lease() { interface="$iface" "$BB" sh "$DHCP" deconfig >/dev/null 2>&1 || :; }
run_iface() {
    iface=$1; wpid=''; dpid=''; lpid=''; connected=0; ready=0; last_state=''
    run_was_stable=0; run_config_ready=0; reason=exited; wpa_exit=unknown
    fifo="$RUN/wlan-supplicant.$$.pipe"
    driver=$(backend "$iface") || { log "WLAN $iface: nl80211 backend missing; rebuild WLAN toolchain"; record "iface=$iface attempt=$attempt event=backend-missing"; remember_failure "iface=$iface attempt=$attempt event=backend-missing"; return 1; }
    cleanup() {
        stop_child "$dpid"; dpid=''
        stop_child "$wpid"; wpa_exit=$child_exit; wpid=''
        # A dead daemon closes the FIFO. Allow the filter to drain before its
        # bounded shutdown; never leave a reader behind between retries.
        n=0
        while [ -n "$lpid" ] && kill -0 "$lpid" 2>/dev/null && [ "$n" -lt 3 ]; do "$BB" sleep 1; n=$((n+1)); done
        stop_child "$lpid"; lpid=''
        "$BB" rm -f "$fifo"
        clear_lease
        "$BB" ip link set dev "$iface" down 2>/dev/null || :
    }
    trap 'cleanup; record "iface=$iface attempt=$attempt event=worker-stopped exit=$wpa_exit"; log "WLAN $iface: service stopped by request"; exit 0' INT TERM HUP
    if ! "$BB" ip link set dev "$iface" up; then
        log "WLAN $iface: link-up failed"; record "iface=$iface attempt=$attempt event=link-up-failed"; remember_failure "iface=$iface attempt=$attempt event=link-up-failed"; trap - INT TERM HUP; return 1
    fi
    [ ! -f "$RUN/wlan-supplicant.txt" ] || "$BB" mv -f "$RUN/wlan-supplicant.txt" "$RUN/wlan-supplicant.previous.txt"
    printf 'WLAN_SUPPLICANT iface=%s attempt=%s backend=%s\n' "$iface" "$attempt" "$driver" > "$RUN/wlan-supplicant.txt"
    "$BB" rm -f "$fifo"
    if ! "$BB" mkfifo -m 600 "$fifo"; then
        log "WLAN $iface: diagnostic pipe failed"; record "iface=$iface attempt=$attempt event=diagnostic-pipe-failed"; remember_failure "iface=$iface attempt=$attempt event=diagnostic-pipe-failed"; cleanup; trap - INT TERM HUP; return 1
    fi
    sanitize_wpa "$iface" < "$fifo" >> "$RUN/wlan-supplicant.txt" & lpid=$!
    # Foreground process with a private control socket. Never use -K/-dd.
    "$WPA" -i "$iface" -D "$driver" -c "$WPA_CONFIG" > "$fifo" 2>&1 & wpid=$!
    started=$(uptime_seconds); ready_at=0; sd_wpa_imported=0
    record "iface=$iface attempt=$attempt event=start backend=$driver pid=$wpid"
    log "WLAN $iface: service starting (attempt $attempt)"
    while kill -0 "$wpid" 2>/dev/null && [ -d "$SYS/class/net/$iface" ]; do
        state=$("$BB" timeout 4 "$CLI" -p "$CTRL" -i "$iface" status 2>/dev/null | "$BB" sed -n 's/^wpa_state=//p')
        case "$state" in
            DISCONNECTED|INACTIVE|INTERFACE_DISABLED|SCANNING|AUTHENTICATING|ASSOCIATING|ASSOCIATED|4WAY_HANDSHAKE|GROUP_HANDSHAKE|COMPLETED) ;;
            *) state='';;
        esac
        now=$(uptime_seconds)
        if [ -n "$state" ]; then
            if [ "$ready" = 0 ]; then
                ready=1; ready_at=$now; run_config_ready=1
                record "iface=$iface attempt=$attempt event=control-ready"
            fi
            if [ "$sd_wpa_imported" = 0 ] && [ -f "$NET_CACHE/pd10-wpa.conf" ] && [ ! -L "$NET_CACHE/pd10-wpa.conf" ]; then
                sd_wpa_imported=1
                if [ "$state" != COMPLETED ] && ! "$BB" grep -q '^network={' "$WPA_CONFIG" 2>/dev/null && import_sd_wpa; then
                    "$BB" timeout 4 "$CLI" -p "$CTRL" -i "$iface" reconfigure >/dev/null 2>&1 || :
                    log "WLAN $iface: imported Wi-Fi profile from SD card"
                    record "iface=$iface attempt=$attempt event=sd-wpa-imported"
                fi
            fi
            if [ "$state" != "$last_state" ]; then
                record "iface=$iface attempt=$attempt event=state value=$state"
                [ "$state" = COMPLETED ] || log "WLAN $iface: service ready, state=$state"
                last_state=$state
            fi
        elif [ "$ready" = 0 ] && [ "$((now-started))" -ge 30 ]; then
            reason=control-timeout; break
        fi
        if [ "$ready" = 1 ] && [ "$((now-ready_at))" -ge 30 ]; then run_was_stable=1; fi
        if [ "$state" = COMPLETED ]; then
            if [ "$connected" = 0 ]; then
                connected=1; log "WLAN $iface: associated, requesting DHCP"
            fi
            if [ -z "$dpid" ] || ! kill -0 "$dpid" 2>/dev/null; then
                if [ -n "$dpid" ]; then wait "$dpid" 2>/dev/null || :; fi
                "$BB" udhcpc -f -i "$iface" -s "$DHCP" -t 3 -T 3 -A 10 >/dev/null 2>&1 & dpid=$!
                record "iface=$iface attempt=$attempt event=dhcp-start pid=$dpid"
            fi
        elif [ -n "$state" ] && [ "$connected" = 1 ]; then
            # A timeout talking to the control socket is not a disconnect.
            stop_child "$dpid"; dpid=''; clear_lease; connected=0
            log "WLAN $iface: disconnected, state=$state"
            record "iface=$iface attempt=$attempt event=disconnected value=$state"
        fi
        "$BB" sleep 3
    done
    [ -d "$SYS/class/net/$iface" ] || reason=interface-removed
    cleanup; trap - INT TERM HUP
    printf 'WLAN_SUPPLICANT_END reason=%s exit=%s control_ready=%s\n' "$reason" "$wpa_exit" "$ready" >> "$RUN/wlan-supplicant.txt"
    record "iface=$iface attempt=$attempt event=$reason exit=$wpa_exit control_ready=$ready"
    if [ "$reason" = interface-removed ]; then log "WLAN $iface: interface removed"; return 2; fi
    [ -f "$RUN/wlan-first-failure.txt" ] || "$BB" cp "$RUN/wlan-supplicant.txt" "$RUN/wlan-first-failure.txt"
    log "WLAN $iface: service failed ($reason, exit=$wpa_exit); diagnostics saved"
    return 1
}
main() {
    "$BB" mkdir -p "$RUN" "$CTRL" || exit 1
    "$BB" chmod 700 "$RUN" "$CTRL" || exit 1
    [ -x "$WPA" ] && [ -x "$CLI" ] && [ -x "$DHCP" ] || { log 'WLAN service binaries missing'; exit 1; }
    for app in ip ifconfig udhcpc timeout awk mkfifo tail; do
        "$BB" --list | "$BB" grep -qx "$app" || { log "WLAN missing BusyBox applet: $app"; exit 1; }
    done
    prepare_config || { log 'WLAN config unavailable or not writable'; exit 1; }
    attempt=0; failures=0; retry_delay=5; previous_iface=''
    while :; do
        iface=$(find_wlan) || { log 'WLAN driver not present; waiting'; "$BB" sleep 5; continue; }
        if [ "$iface" != "$previous_iface" ]; then failures=0; retry_delay=5; previous_iface=$iface; fi
        attempt=$((attempt+1))
        run_iface "$iface"; result=$?
        if [ "$result" = 2 ]; then previous_iface=''; continue; fi
        if [ "$WPA_CONFIG" != "$RUN/wpa.conf" ] && [ "$run_config_ready" = 0 ] &&
            { [ "$reason" = exited ] || [ "$reason" = control-timeout ]; }; then
            log 'WLAN persistent configuration failed to start; using RAM-only configuration'
            record 'event=persistent-config-fallback reason=supplicant-startup'
            prepare_ram_config || { log 'WLAN RAM configuration unavailable'; return 1; }
            failures=0; retry_delay=5; continue
        fi
        if [ "$run_was_stable" = 1 ]; then failures=0; retry_delay=5; fi
        failures=$((failures+1))
        if [ "$failures" -ge 5 ]; then
            log "WLAN $iface: stopped after $failures consecutive failures; see wlan-first-failure.txt"
            record "iface=$iface attempt=$attempt event=retry-limit failures=$failures"
            return 1
        fi
        record "iface=$iface attempt=$attempt event=retry delay=$retry_delay failures=$failures"
        "$BB" sleep "$retry_delay"
        retry_delay=$((retry_delay*2)); [ "$retry_delay" -le 40 ] || retry_delay=40
    done
}
case "${1:-}" in
    --library) ;;
    --print-config) config_content ;;
    '') main ;;
    *) printf 'Usage: %s [--library|--print-config]\n' "$0" >&2; exit 2 ;;
esac
