#!/usr/bin/env bash
set -Eeuo pipefail
umask 077
command -v adb >/dev/null || { echo 'Install ADB: sudo pacman -S android-tools'; exit 1; }
mapfile -t serials < <(timeout 10 adb devices | awk '$2=="device"{print $1}')
[[ ${#serials[@]} == 1 ]] || { echo 'Connect exactly one authorized stock PD10.'; exit 1; }
a=(adb -s "${serials[0]}")
board=$(timeout 10 "${a[@]}" shell getprop ro.product.board | tr -d '\r\n')
[[ $board == yecon75_tb_ics ]] || { echo 'Unexpected board; stopped.'; exit 1; }
echo 'Stock Android: enable Wi-Fi and verify that the displayed date/time is correct.'
read -r -p 'When ready, press Enter to collect the report: ' _
out=$(mktemp "$PWD/PD10-stock-radio-rtc-XXXXXXXX.txt")
{
 printf 'PD10 stock radio and RTC inventory\nboard=%s\n' "$board"
 timeout 40 "${a[@]}" shell '
 for p in /proc/version /proc/interrupts /proc/iomem /proc/modules /proc/partitions /proc/mtd; do echo "--- $p"; cat "$p" 2>&1; done
 echo "--- System clock"; date; date -u
 echo "--- Hardware RTC"; for f in /proc/driver/rtc /sys/class/rtc/rtc*/name /sys/class/rtc/rtc*/date /sys/class/rtc/rtc*/time /sys/class/rtc/rtc*/since_epoch; do [ -r "$f" ] || continue; echo "$f"; cat "$f" 2>&1; done
 echo "--- Wi-Fi service state (no credentials)"; getprop wlan.driver.status; getprop init.svc.wpa_supplicant
 echo "--- SDIO IDs"; for f in /sys/bus/sdio/devices/*; do [ -d "$f" ] || continue; for k in vendor device class modalias; do echo "$f/$k"; cat "$f/$k" 2>&1; done; done
 echo "--- SDIO host association"; ls -l /sys/class/mmc_host /sys/bus/mmc/devices /sys/bus/sdio/devices 2>&1
 echo "--- modules / firmware / EGL / HAL filenames (no content)"; ls /system/lib/modules /system/etc/firmware /system/lib/egl /system/lib/hw /system/lib/omx /vendor/firmware /vendor/lib/egl 2>&1
 echo "--- platform device names"; ls /sys/bus/platform/devices /sys/bus/i2c/devices /sys/class/rfkill 2>&1
 echo "--- selected hardware properties"; for p in ro.board.platform ro.hardware ro.mediatek.platform ro.product.board; do echo "$p=$(getprop "$p")"; done
 ' || echo 'ADB report incomplete or timeout'
} > "$out"
echo "Review hardware report before sharing: $out"
