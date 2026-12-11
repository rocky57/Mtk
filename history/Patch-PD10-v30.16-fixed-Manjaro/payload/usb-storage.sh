#!/bin/busybox sh
# PD10 composite CDC ACM + external SD (exclusive RW for marked card). Never export eMMC.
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
CIDPARAM=/sys/module/pd10_msdc_pio/parameters/write_cid
SLIDES=$LOG/slides
MP=/mnt/logcard
media_pid=''
mounted=0
mounted_dev=''
card=''
marked=0
storage_status() { printf '%s\n' "$*" > "$LOG/sd-stage.tmp"; $BB mv -f "$LOG/sd-stage.tmp" "$LOG/sd-stage.txt"; }
audio_status() { printf '%s\n' "$*" > "$LOG/audio-status.tmp"; $BB mv -f "$LOG/audio-status.tmp" "$LOG/audio-status.txt"; }
lock_writes() { printf '0\n' > "$PARAM" && gate_locked; }
# Only this process controls mounts and the LUN. No concurrent local FAT
# mount while host has a writable LUN. Keep the CID gate fail-closed.
not_mounted() { $BB awk -v d="/dev/$1" -v m="$MP" '$2==m || $1==d || $1~("^" d "p[0-9]+$"){bad=1} END{exit bad?1:0}' /proc/mounts; }
mount_local() {
 id=$1; disk=${id%% *}
 [ "$mounted" = 0 ] && lock_writes && [ "$(find_sd /sys)" = "$id" ] && not_mounted "$disk" || return 1
 $BB blockdev --setro "/dev/$disk" || return 1
 for part in /sys/block/"$disk"/"$disk"p* /sys/block/"$disk"; do
  [ -r "$part/dev" ] || continue
  candidate=/dev/${part##*/}; [ -b "$candidate" ] || continue
  if $BB timeout -s KILL 20 $BB mount -t vfat -o ro,nosuid,nodev,noexec "$candidate" "$MP"; then
   mounted=1; mounted_dev=$candidate
   [ "$(find_sd /sys)" = "$id" ] || return 1
   marked=0
   if [ -f "$MP/PD10-LOG.OK" ] && [ "$($BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-LOG.OK")" = PD10-LOG-CARD ]; then marked=1; fi
   storage_status 'LOCAL FAT RO / MEDIA'
   return 0
  fi
 done
 return 1
}
start_local() {
 [ "$mounted" = 1 ] && [ -z "$media_pid" ] || return 0
 $BB rm -f "$LOG/media-stop" "$LOG/audio-list.tmp" "$LOG/audio-toggle" "$LOG/audio-next"
 $BB sh /bin/pd10-media-worker.sh >> "$LOG/media-worker.txt" 2>&1 & media_pid=$!
}
stop_local() {
 # Signal the media worker and wait for every child to finish. Never use
 # lazy unmount. If a hardware operation wedges, leave USB LUN empty.
 if [ -n "$media_pid" ]; then
  : > "$LOG/media-stop"
  n=0
  while kill -0 "$media_pid" 2>/dev/null; do
   [ "$n" -lt 100 ] || { storage_status 'MEDIA BUSY / USB NOT EXPORTED'; return 1; }
   n=$((n+1)); $BB sleep 1
  done
  wait "$media_pid" 2>/dev/null || :; media_pid=''
 fi
 if [ "$mounted" = 1 ]; then
  $BB timeout -s KILL 15 $BB umount "$MP" || { storage_status 'UNMOUNT FAILED / USB NOT EXPORTED'; return 1; }
  mounted=0; mounted_dev=''
 fi
 [ -z "$card" ] || not_mounted "${card%% *}" || return 1
 return 0
}
attach() (
 id=$1; mode=$2; disk=${id%% *}; cid=${id#* }; dev=/dev/$disk
 [ -b "$dev" ] && [ "$(find_sd /sys)" = "$id" ] && gate_locked && not_mounted "$disk" || return 1
 exec 9< "$dev" || return 1
 [ "$(find_sd /sys)" = "$id" ] || return 1
 if [ "$mode" = RW ]; then
  [ -w "$CIDPARAM" ] && [ -w "$PARAM" ] || return 1
  printf '%s' "$cid" > "$CIDPARAM" || return 1
  [ "$($BB cat "$CIDPARAM")" = "$cid" ] || return 1
  [ "$(find_sd /sys)" = "$id" ] || return 1
  $BB blockdev --setrw "$dev" || return 1
  [ "$($BB cat "/sys/block/$disk/ro")" = 0 ] || return 1
  printf '0\n' > "$LUN/ro" && [ "$($BB cat "$LUN/ro")" = 0 ] || return 1
  printf '1\n' > "$PARAM" || return 1
  case "$($BB cat "$PARAM")" in Y|1) ;; *) return 1;; esac
 else
  $BB blockdev --setro "$dev" && printf '1\n' > "$LUN/ro" || return 1
  [ "$($BB cat "/sys/block/$disk/ro")" = 1 ] && [ "$($BB cat "$LUN/ro")" = 1 ] || return 1
 fi
 [ "$(find_sd /sys)" = "$id" ] && not_mounted "$disk" || return 1
 $BB timeout -s KILL 15 $BB sh -c 'printf "%s\n" "$1" > "$2"' pd10 /proc/self/fd/9 "$LUN/file" || return 1
 [ "$(find_sd /sys)" = "$id" ] && [ "$(lun_path)" = "$dev" ]
)
detach() {
 current=$(lun_path) || return 1
 [ -z "$current" ] && return 0
 $BB timeout -s KILL 15 $BB sh -c 'printf "\n" > "$1"' pd10 "$LUN/file" || return 1
 current=$(lun_path) && [ -z "$current" ]
}
# After LUN is empty, flush and restore the block gate, before local mount.
reclaim() {
 detach || return 1
 if [ -n "$card" ] && [ "$(find_sd /sys)" = "$card" ]; then
  disk=${card%% *}
  # Flush while the CID gate still permits any queued writes; no host LUN.
  $BB timeout -s KILL 15 $BB blockdev --flushbufs "/dev/$disk" || return 1
  lock_writes && $BB blockdev --setro "/dev/$disk" || return 1
 else lock_writes || return 1; fi
 return 0
}
main() {
 lock_writes || { msg 'SD write gate missing'; return 1; }
 msg 'waiting for PD10 UDC'; storage_status 'WAITING FOR SD'
 count=0; udc=''
 while [ "$count" -lt 30 ]; do
  for u in /sys/class/udc/*; do
   [ -r "$u/state" ] || continue
   case "$($BB readlink -f "$u")" in */c1210000.usb/*) udc=${u##*/};; esac
  done
  [ -z "$udc" ] || break
  count=$((count+1)); $BB sleep 1
 done
 mass=0
 if [ -n "$udc" ] && setup_acm; then
  setup_mass && mass=1
  if [ "$mass" = 1 ] && ! printf '%s\n' "$udc" > "$G/UDC"; then $BB rm -f "$G/configs/c.1/mass_storage.sd"; mass=0; fi
  if [ "$mass" = 0 ]; then $BB rm -f "$G/configs/c.1/mass_storage.sd"; printf '%s\n' "$udc" > "$G/UDC" || :; fi
 fi
 [ "$mass" = 1 ] && msg 'composite bound; waiting for external SD' || msg 'mass unavailable; local media only'
 attached=''; tried=''
 while :; do
  state=$($BB cat "/sys/class/udc/$udc/state" 2>/dev/null)
  id=$(find_sd /sys) || id=''
  if [ -n "$attached" ]; then
   current=$(lun_path) || { $BB sleep 3; continue; }
   link=$($BB cat /sys/bus/platform/devices/c1210000.usb/usb_link 2>/dev/null)
   disconnected=0
   # Suspended/reset/enumerating are not physical disconnects.
   case "$link" in *'READY=1 VBUS=0 '*|*'READY=1 VBUS=1 '*|*'READY=1 VBUS=2 '*) [ "$state" = 'not attached' ] && disconnected=1;; esac
   if [ -z "$current" ] || [ "$id" != "$attached" ] || [ "$disconnected" = 1 ]; then
    if ! reclaim; then msg 'eject pending; do not remove card'; $BB sleep 3; continue; fi
    msg 'SD reclaimed; local media RO'; attached=''
    [ "$disconnected" = 0 ] || tried=''
   else $BB sleep 2; continue; fi
  fi
  if [ "$id" != "$card" ]; then
   stop_local || { $BB sleep 2; continue; }
   lock_writes || return 1
   card=$id; marked=0; tried=''
   $BB rm -f "$SLIDES/current.ppm" "$SLIDES/pending.ppm"
  fi
  [ -n "$card" ] || { storage_status 'NO SD CARD'; audio_status 'No SD card'; $BB sleep 2; continue; }
  if [ "$state" = 'not attached' ]; then
   link=$($BB cat /sys/bus/platform/devices/c1210000.usb/usb_link 2>/dev/null)
   case "$link" in *'READY=1 VBUS=0 '*|*'READY=1 VBUS=1 '*|*'READY=1 VBUS=2 '*) tried='';; esac
  fi
  # Mount only if no LUN is open. Verify the marker while locally RO.
  if [ "$mounted" = 0 ]; then
   if ! mount_local "$card"; then storage_status 'FAT MOUNT FAILED'; $BB sleep 5; continue; fi
  fi
  if [ "$mass" = 1 ] && [ "$state" = configured ] && [ "$tried" != "$card" ]; then
   # For RW, require exact legacy opt-in marker on this dedicated FAT card.
   mode=RO; [ "$marked" = 0 ] || mode=RW
   stop_local || { $BB sleep 2; continue; }
   tried=$card
   if attach "$card" "$mode"; then
    attached=$card; msg "SD $mode exported: /dev/${card%% *} (host mount not verified)"
    storage_status "PC OWNER / $mode"; audio_status 'Eject SD on PC for local media'
   else
    # An attach failure may have opened a LUN. Do not mount locally until
    # it is definitely empty and the write gate is locked again.
    attached=$card
    if reclaim; then attached=''; msg 'SD export failed; ACM retained'; else msg 'SD export cleanup pending'; fi
   fi
  else start_local; fi
  $BB sleep 2
 done
}
[ "${1:-}" = --library ] || main
