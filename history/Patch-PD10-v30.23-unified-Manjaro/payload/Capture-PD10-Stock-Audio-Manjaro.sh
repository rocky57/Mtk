#!/usr/bin/env bash
# Read-only diagnostic of original Android. Does not root, flash or write settings.
set -Eeuo pipefail
umask 077
if ! command -v adb >/dev/null; then
 echo 'ADB is missing. On Manjaro: sudo pacman -S --needed android-tools' >&2; exit 1
fi
adb start-server >/dev/null
mapfile -t devices < <(adb devices | awk '$2=="device"{print $1}')
if [[ ${#devices[@]} != 1 ]]; then echo 'Connect exactly one authorized Android device (USB debugging); check adb devices.' >&2; adb devices; exit 1; fi
serial=${devices[0]}; a=(adb -s "$serial")
out=$(mktemp -d "$PWD/PD10-stock-audio-XXXXXXXX")
run() { local f=$1; shift; if ! timeout 15 "${a[@]}" shell "$@" > "$out/$f" 2>&1; then echo "Unavailable: $f"; fi; }
echo 'Boot original Android, not TabletOS Recovery. Stop audio playback now.'
read -r -p 'Press Enter to capture idle audio: ' _
run audio-idle.txt 'cat /proc/audio'
run battery.txt 'dumpsys battery'
run audio-cards.txt 'cat /proc/asound/cards'
run wifi-sdio-ids.txt 'for d in /sys/bus/sdio/devices/*; do for f in vendor device class modalias; do if [ -r "$d/$f" ]; then echo "$d/$f"; cat "$d/$f"; fi; done; done'
run android-kernel.txt 'uname -a'
echo 'Start a song on the PD10 speakers at LOW volume and keep it playing.'
read -r -p 'Press Enter during playback: ' _
for i in 1 2 3; do run "audio-playing-$i.txt" 'cat /proc/audio'; sleep 1; done
if grep -q 'AFE_DAC_CON0' "$out/audio-idle.txt" && grep -q 'AFE_DAC_CON0' "$out/audio-playing-1.txt"; then echo 'Audio register snapshots captured.'; else echo 'WARNING: /proc/audio absent or inaccessible. No root attempted.'; fi
tar -czf "$out.tar.gz" -C "$out" .
printf 'Send this file: %s\n' "$out.tar.gz"
