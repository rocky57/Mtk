#!/usr/bin/env bash
# Receive-only capture from an already connected, voltage-compatible TTL adapter.
set -euo pipefail
port=${1:-/dev/ttyUSB0}
baud=${2:-921600}
[[ "$baud" =~ ^(921600|115200)$ ]] || { echo 'Use 921600 (stock UART3) or 115200.' >&2; exit 1; }
[[ "$port" =~ ^/dev/tty(USB|ACM)[0-9]+$ && -c "$port" ]] || { echo 'Specify the connected USB TTL adapter, e.g. /dev/ttyUSB0.' >&2; exit 1; }
[[ -r "$port" && -w "$port" ]] || { echo 'Serial device permission denied. Check your Manjaro serial group.' >&2; exit 1; }
out="PD10-uart-$(date +%Y%m%d-%H%M%S).log"
(set -o noclobber; : > "$out")
stty -F "$port" "$baud" raw -echo cs8 -cstopb -parenb -crtscts -ixon -ixoff clocal -hupcl
printf 'Capturing %s at %s baud, 8N1, no flow control. Power on PD10. Stop with Ctrl+C.\nFile: %s\n' "$port" "$baud" "$out"
cat "$port" | tee "$out"
