#!/bin/busybox sh
# PD10 composite CDC ACM + external SD (read-only). Never export eMMC.
# Only this worker controls the LUN. No USB input command interpreter.
BB=/bin/busybox
LOG=/run/pd10
ROOT=$LOG/usb-config
G=$ROOT/usb_gadget/pd10
LUN=$G/functions/mass_storage.sd/lun.0
PARAM=/sys/module/pd10_msdc_pio/parameters/allow_writes
msg() { printf 'USB STORAGE %s\n' "$*" > "$LOG/usb-storage.tmp"; $BB mv "$LOG/usb-storage.tmp" "$LOG/usb-storage.txt"; }
# Match a unique *whole disk*, MMC card type and exact MSDC1 ancestry;
# do not accept a guessed mmcblk index, partition, MMC or SDIO card.
find_sd() {
 root=$1; result=''
 for b in "$root"/block/mmcblk*; do
  [ -r "$b/device/type" ] || continue
  n=${b##*/}; case "$n" in mmcblk[0-9]*) ;; *) continue;; esac
  case "${n#mmcblk}" in ''|*[!0-9]*) continue;; esac
  [ "$($BB cat "$b/device/type")" = SD ] || continue
  case "$($BB readlink -f "$b")" in */c1230000.mmc/*) ;; *) continue;; esac
  cid=$($BB cat "$b/device/cid" 2>/dev/null) || continue
  [ "${#cid}" = 32 ] || continue
  case "$cid" in *[!0-9a-fA-F]*) continue;; esac
  [ -z "$result" ] || return 1
  result="$n $cid"
 done
 [ -n "$result" ] || return 1
 printf '%s\n' "$result"
}
setup_acm() {
 $BB mkdir -p "$ROOT" && $BB mount -t configfs configfs "$ROOT" &&
 $BB mkdir "$G" &&
 printf '0x1d6b\n' > "$G/idVendor" && printf '0x0104\n' > "$G/idProduct" &&
 printf '0x0200\n' > "$G/bcdUSB" &&
 printf '0xef\n' > "$G/bDeviceClass" && printf '0x02\n' > "$G/bDeviceSubClass" && printf '0x01\n' > "$G/bDeviceProtocol" &&
 printf 'high-speed\n' > "$G/max_speed" &&
 $BB mkdir "$G/strings/0x409" "$G/configs/c.1" &&
 printf 'TabletOS\n' > "$G/strings/0x409/manufacturer" &&
 printf 'PD10 Nano Home\n' > "$G/strings/0x409/product" &&
 $BB mkdir "$G/configs/c.1/strings/0x409" &&
 printf 'PD10 CDC ACM and SD\n' > "$G/configs/c.1/strings/0x409/configuration" &&
 printf '0x80\n' > "$G/configs/c.1/bmAttributes" && printf '100\n' > "$G/configs/c.1/MaxPower" &&
 $BB mkdir "$G/functions/acm.debug" && $BB ln -s "$G/functions/acm.debug" "$G/configs/c.1/acm.debug"
}
setup_mass() {
 $BB mkdir "$G/functions/mass_storage.sd" &&
 printf '1\n' > "$LUN/removable" && printf '1\n' > "$LUN/ro" &&
 printf '0\n' > "$LUN/cdrom" && printf '1\n' > "$G/functions/mass_storage.sd/stall" &&
 [ "$($BB cat "$LUN/ro")" = 1 ] &&
 $BB ln -s "$G/functions/mass_storage.sd" "$G/configs/c.1/mass_storage.sd"
}
# The MUSB gadget start in 5.19 rejects a function driver max_speed below
# HIGH. The existing PD10 controller still caps the actual bus at FULL.
# Run the real backing-file write in a separate process with a timeout.
# Require the SD command-level gate AND read-only block device before opening.
gate_locked() {
 [ -r "$PARAM" ] || return 1
 case "$($BB cat "$PARAM")" in N|0) return 0;; *) return 1;; esac
}
lun_path() { $BB timeout -s KILL 5 $BB cat "$LUN/file"; }
attach() (
 id=$1; disk=${id%% *}; dev=/dev/$disk
 [ -b "$dev" ] && gate_locked || return 1
 [ "$(find_sd /sys)" = "$id" ] || return 1
 # Hold the MMC block open across the identity check and configfs open.
 # mmc_blk_open takes a kref; the pinned kernel releases the disk index
 # only in mmc_blk_kref_release, so another card cannot reuse it here.
 exec 9< "$dev" || return 1
 [ "$(find_sd /sys)" = "$id" ] || return 1
 $BB blockdev --setro "$dev" || return 1
 [ "$($BB cat "/sys/block/$disk/ro")" = 1 ] && [ "$($BB cat "$LUN/ro")" = 1 ] || return 1
 [ "$(find_sd /sys)" = "$id" ] && gate_locked || return 1
 $BB timeout -s KILL 8 $BB sh -c 'printf "%s\n" "$1" > "$2"' pd10 /proc/self/fd/9 "$LUN/file" || return 1
 [ "$(find_sd /sys)" = "$id" ] && [ "$(lun_path)" = "$dev" ]
)
detach() {
 current=$(lun_path) || return 1
 [ -z "$current" ] && return 0
 # The pinned 5.19 configfs ABI has no forced_eject. Normal ejection may
 # be refused while a host prevents medium removal. Never replace a LUN
 # in that situation; retry after safe host eject/cable disconnect.
 $BB timeout -s KILL 8 $BB sh -c 'printf "\n" > "$1"' pd10 "$LUN/file" || return 1
 current=$(lun_path) && [ -z "$current" ]
}
main() {
 msg 'waiting for PD10 UDC'
 count=0; udc=''
 while [ "$count" -lt 30 ]; do
  for u in /sys/class/udc/*; do
   [ -r "$u/state" ] || continue
   case "$($BB readlink -f "$u")" in */c1210000.usb/*) udc=${u##*/};; esac
  done
  [ -z "$udc" ] || break
  count=$((count+1)); $BB sleep 1
 done
 [ -n "$udc" ] || { msg 'PD10 UDC unavailable'; return 1; }
 setup_acm || { msg 'configfs/ACM setup failed'; return 1; }
 mass=0; setup_mass && mass=1
 # Bind exactly one composite gadget. On mass function bind failure, retry
 # once as ACM-only; don't attempt to share a controller with g_serial.
 if [ "$mass" = 1 ] && ! printf '%s\n' "$udc" > "$G/UDC"; then
  $BB rm -f "$G/configs/c.1/mass_storage.sd" || return 1
  mass=0
 fi
 if [ "$mass" = 0 ]; then
  $BB rm -f "$G/configs/c.1/mass_storage.sd"
  printf '%s\n' "$udc" > "$G/UDC" || { msg 'ACM bind failed'; return 1; }
  msg 'ACM only; mass storage unavailable'; return 0
 fi
 msg 'composite bound; waiting for external SD'
 attached=''; tried=''; last_link=0
 while :; do
  state=$($BB cat "/sys/class/udc/$udc/state" 2>/dev/null)
  link=0; case "$state" in configured|suspended) link=1;; esac
  id=$(find_sd /sys) || id=''
  # Honor host eject until disconnect or card replacement. A disconnected
  # host may get the same read-only card again on the next attachment.
  if [ "$last_link" = 1 ] && [ "$link" = 0 ]; then tried=''; fi
  last_link=$link
  if [ -n "$attached" ] && { [ "$attached" != "$id" ] || [ "$(lun_path)" != "/dev/${attached%% *}" ]; }; then
   if [ "$attached" != "$id" ] && ! detach; then msg 'eject pending; no new media'; $BB sleep 3; continue; fi
   attached=''; msg 'media ejected/removed'
  fi
  if [ -z "$id" ]; then
   tried=''; detach || msg 'eject pending; no new media'
  elif [ -z "$attached" ] && [ "$tried" != "$id" ] && [ "$state" = configured ]; then
   # No new attachment until any old/failed medium was released.
   if ! detach; then msg 'eject pending; no new media'; $BB sleep 3; continue; fi
   tried=$id
   if attach "$id"; then attached=$id; msg "SD RO exported: /dev/${id%% *} (host mount not verified)"
   else detach || :; msg 'SD export failed; ACM retained'; fi
  fi
  $BB sleep 3
 done
}
# Source only for the isolated host policy test. PID1 never passes arguments.
[ "${1:-}" = --library ] || main
