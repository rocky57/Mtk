#!/usr/bin/env bash
set -euo pipefail
shopt -s nullglob
ports=(/dev/ttyACM[0-9]*)
if [[ $# -gt 1 ]]; then echo 'Usage: bash PD10-USB-capture.sh [/dev/ttyACM0]' >&2; exit 2; fi
if [[ $# == 0 ]]; then
 if (( ${#ports[@]} != 1 )); then printf 'Expected one CDC ACM port; found: %s\n' "${ports[*]:-none}" >&2; echo 'Check lsusb and sudo dmesg -w; specify port if multiple.' >&2; exit 1; fi
 port=${ports[0]}
else port=$1; fi
[[ $port =~ ^/dev/ttyACM[0-9]+$ && -c $port ]] || { echo 'No CDC ACM device; enumeration not confirmed.' >&2; exit 1; }
out="PD10-USB-$(date +%Y%m%d-%H%M%S).log"
[[ -r $port && -w $port ]] || { echo 'Run with serial group access or sudo for capture only.' >&2; exit 1; }
stty -F "$port" 115200 raw -echo clocal -hupcl -ixon -ixoff -crtscts
printf 'Reading %s into %s (Ctrl+C to stop; unplug/replug then rerun if needed)\n' "$port" "$out"
cat "$port" | tee "$out"
