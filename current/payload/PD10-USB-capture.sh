#!/usr/bin/env bash
set -euo pipefail
shopt -s nullglob
if [[ $# -gt 1 || ${1:-} == -h || ${1:-} == --help ]]; then
 echo 'Usage: bash PD10-USB-capture.sh [/dev/ttyACM0 | /dev/cu.usbmodem...]' >&2
 exit 2
fi
target=${1:-}
os=$(uname -s)
detect_ports() {
 if [[ $os == Darwin ]]; then
  ports=(/dev/cu.usbmodem*)
 else
  ports=(/dev/ttyACM[0-9]*)
 fi
}
wait_for_port() {
 local announced=0
 while true; do
  if [[ -n $target ]]; then
   if [[ -c $target ]]; then port=$target; return 0; fi
  else
   detect_ports
   if (( ${#ports[@]} == 1 )); then port=${ports[0]}; return 0; fi
   if (( ${#ports[@]} > 1 )); then
    printf 'Multiple CDC ACM ports found: %s\nSpecify one explicitly.\n' "${ports[*]}" >&2
    exit 1
   fi
  fi
  if (( announced == 0 )); then
   printf 'Waiting for PD10 CDC ACM device (%s)... Ctrl+C to stop.\n' "${target:-auto}" >&2
   announced=1
  fi
  sleep 0.5
 done
}
out="PD10-USB-$(date +%Y%m%d-%H%M%S).log"
trap 'printf "\nStopped; log saved in %s\n" "$out" >&2; exit 0' INT TERM
while true; do
 wait_for_port
 [[ $port =~ ^/dev/(ttyACM[0-9]+|cu\.usbmodem[^/]+)$ && -c $port ]] || { echo "Invalid CDC ACM device: $port" >&2; exit 1; }
 [[ -r $port && -w $port ]] || { echo "Run with serial group access or sudo for capture: $port" >&2; exit 1; }
 if [[ $os == Darwin ]]; then
  stty -f "$port" 115200 raw -echo clocal -hupcl -ixon -ixoff -crtscts 2>/dev/null || stty -f "$port" 115200 raw -echo clocal -hupcl
 else
  stty -F "$port" 115200 raw -echo clocal -hupcl -ixon -ixoff -crtscts
 fi
 printf 'Connected: %s -> %s (Ctrl+C to stop)\n' "$port" "$out" >&2
 cat "$port" | tee -a "$out" || true
 printf 'Disconnected from %s; waiting for reconnect...\n' "$port" >&2
 sleep 0.5
done
