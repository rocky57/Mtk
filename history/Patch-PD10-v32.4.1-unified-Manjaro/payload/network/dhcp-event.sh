#!/bin/busybox sh
# BusyBox udhcpc hook. Owns only the designated wireless interface.
set -uf
umask 077
BB=${PD10_BB:-/bin/busybox}
RUN=${PD10_RUN:-/run/pd10}
RESOLV=${PD10_RESOLV:-/etc/resolv.conf}
iface=${interface:-}
case "$iface" in ''|lo|.|..|*[!a-zA-Z0-9_.-]*) exit 1;; esac
[ "${#iface}" -le 15 ] || exit 1
ipv4() { printf '%s\n' "$1" | "$BB" awk -F. 'NF!=4{exit 1}{for(i=1;i<=4;i++)if($i !~ /^[0-9]+$/ || length($i)>3 || $i+0>255)exit 1}'; }
cleanup() {
    "$BB" ip -4 route del default dev "$iface" 2>/dev/null || :
    "$BB" ifconfig "$iface" 0.0.0.0 2>/dev/null || :
    # Only remove the DNS file if this worker installed it and it still matches.
    if [ -f "$RUN/dns.$iface" ] && "$BB" cmp -s "$RUN/dns.$iface" "$RESOLV"; then
        : > "$RESOLV"
    fi
    "$BB" rm -f "$RUN/dns.$iface" "$RUN/lease.$iface"
}
case "${1:-}" in
 deconfig|nak|leasefail) cleanup; exit 0;;
 bound|renew) ;;
 *) exit 0;;
esac
ipv4 "${ip:-}" && ipv4 "${subnet:-}" && [ "$ip" != 0.0.0.0 ] || exit 1
# Do not replace routes belonging to another interface.
"$BB" ifconfig "$iface" "$ip" netmask "$subnet" up || exit 1
"$BB" ip -4 route del default dev "$iface" 2>/dev/null || :
for gw in ${router:-}; do
    ipv4 "$gw" || continue
    if "$BB" ip -4 route add default via "$gw" dev "$iface" metric 100; then break; fi
done
# Resolve names through DHCP DNS; no shell evaluation of network input.
"$BB" mkdir -p "${RESOLV%/*}" "$RUN" || exit 1
n=0; : > "$RUN/dns.$iface.tmp"
for ns in ${dns:-}; do
    ipv4 "$ns" || continue
    printf 'nameserver %s\n' "$ns" >> "$RUN/dns.$iface.tmp"
    n=$((n+1)); [ "$n" -lt 3 ] || break
done
if [ "$n" -gt 0 ]; then
    "$BB" cp "$RUN/dns.$iface.tmp" "$RESOLV" && "$BB" mv -f "$RUN/dns.$iface.tmp" "$RUN/dns.$iface" || exit 1
else
    if [ -f "$RUN/dns.$iface" ] && "$BB" cmp -s "$RUN/dns.$iface" "$RESOLV"; then : > "$RESOLV"; fi
    "$BB" rm -f "$RUN/dns.$iface.tmp" "$RUN/dns.$iface"
fi
printf '%s\n' "$ip" > "$RUN/lease.$iface"
printf 'WLAN %s: DHCP IPv4 configured\n' "$iface" > "$RUN/wlan-status.tmp"
"$BB" mv -f "$RUN/wlan-status.tmp" "$RUN/wlan-status.txt"
