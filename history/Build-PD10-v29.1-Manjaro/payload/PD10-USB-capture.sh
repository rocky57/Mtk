#!/usr/bin/env bash
set -euo pipefail
# Device-mode CDC ACM logs; no adb/root shell or filesystem exposure.
port=${1:-/dev/ttyACM0}
[[ $port =~ ^/dev/ttyACM[0-9]+$ ]] || { echo 'Specify /dev/ttyACM0 or another actual CDC ACM device'; exit 2; }
[[ -c $port ]] || { echo "No CDC ACM device at $port; USB enumeration not confirmed"; exit 1; }
out="PD10-USB-$(date +%Y%m%d-%H%M%S).log"
if [[ ! -r $port || ! -w $port ]]; then echo "No permission for $port; use the proper serial group or sudo for capture only"; exit 1; fi
stty -F "$port" 115200 raw -echo -ixon -ixoff -crtscts
printf 'Reading %s into %s (Ctrl+C to stop)\n' "$port" "$out"
cat "$port" | tee "$out"
