#!/usr/bin/env bash
# Read-only ADB acquisition. The user plays an existing song through the
# original Android speaker. No flash, rooting, system changes or upload.
set -Eeuo pipefail
umask 077
[[ $# == 1 ]] || { echo "Usage: $0 OUTPUT-DIRECTORY";exit 2; }
command -v adb >/dev/null || { echo 'sudo pacman -S --needed android-tools' >&2;exit 1; }
adb start-server >/dev/null
mapfile -t serials < <(adb devices | awk '$2=="device"{print $1}')
[[ ${#serials[@]} == 1 ]] || { echo 'Podlacz tylko PD10 z wlaczonym debugowaniem USB (oryginalny Android).'; exit 1; }
a=(adb -s "${serials[0]}")
model=$(timeout 8 "${a[@]}" shell getprop ro.product.device | tr -d '\r')
board=$(timeout 8 "${a[@]}" shell getprop ro.product.board | tr -d '\r')
version=$(timeout 8 "${a[@]}" shell uname -r | tr -d '\r')
[[ $version == 3.0.13* && ( $model == *yecon* || $board == *yecon* ) ]] || { echo "Niepotwierdzony PD10: device=$model board=$board kernel=$version";exit 1; }
out=$1;mkdir -p "$out";printf '%s\n' "$model" "$board" "$version" > "$out/device.txt"
echo 'Wlacz teraz utwor w fabrycznym Androidzie na GLOSNIKU (niska glosnosc, odlaczone sluchawki).'
read -r -p 'Gdy slychac muzyke, nacisnij Enter: ' _
timeout 15 "${a[@]}" shell dumpsys media.audio_flinger > "$out/audio-flinger.txt"
for i in $(seq 1 12); do
 timeout 5 "${a[@]}" shell cat /proc/audio > "$out/audio-playing-$i.txt" || :
 sleep 0.18
done
# All parsing is performed on the Manjaro host, not Android's limited shell.
echo 'Zakonczono przechwytywanie. Mozesz zatrzymac utwor.'
