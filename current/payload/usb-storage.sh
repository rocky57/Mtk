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
# HIGH. Actual negotiated speed follows the compiled PD10 DT and PHY.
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
boot_log_attempted=0
local_after_eject=0
attached_confirmed=0
storage_status() {
 previous_stage=$($BB cat "$LOG/sd-stage.txt" 2>/dev/null) || previous_stage=''
 [ "$previous_stage" != "$*" ] || return 0
 printf '%s\n' "$*" > "$LOG/sd-stage.tmp"; $BB mv -f "$LOG/sd-stage.tmp" "$LOG/sd-stage.txt"
 { printf '%s ' "$( $BB cut -d ' ' -f1 /proc/uptime )"; printf '%s\n' "$*"; } >> "$LOG/sd-timing.txt"
 $BB tail -n 40 "$LOG/sd-timing.txt" > "$LOG/sd-timing.tmp" && $BB mv "$LOG/sd-timing.tmp" "$LOG/sd-timing.txt"
}
audio_status() { printf '%s\n' "$*" > "$LOG/audio-status.tmp"; $BB mv -f "$LOG/audio-status.tmp" "$LOG/audio-status.txt"; }
photo_status() { printf '%s\n' "$*" > "$LOG/photo-status.tmp"; $BB mv -f "$LOG/photo-status.tmp" "$LOG/photo-status.txt"; }
# Successful host ejection leaves the gadget configured with an empty LUN.
# That is a local-media session until physical unplug/replug. An attach failure
# alone never authorizes local reads while the PC is still requesting storage.
local_media_allowed() { [ "$1" != configured ] || [ "$2" = 1 ]; }
lock_writes() { printf '0\n' > "$PARAM" && gate_locked; }
# Only this process controls mounts and the LUN. No concurrent local FAT
# mount while host has a writable LUN. Keep the CID gate fail-closed.
not_mounted() { $BB awk -v d="/dev/$1" -v m="$MP" '$2==m || $1==d || $1~("^" d "p[0-9]+$"){bad=1} END{exit bad?1:0}' /proc/mounts; }
sd_touch_cal_stage() {
 if [ -f "$MP/pd10-touch-cal.conf" ] && [ ! -L "$MP/pd10-touch-cal.conf" ]; then
  if [ -f "$LOG/touch-cal-save-request" ] && [ ! -L "$LOG/touch-cal-save-request" ]; then
   return 0
  fi
  if $BB timeout -s KILL 5 $BB head -c 256 "$MP/pd10-touch-cal.conf" > "$LOG/sd-touch-cal.conf.tmp" 2>/dev/null &&
     [ -s "$LOG/sd-touch-cal.conf.tmp" ]; then
   $BB mv -f "$LOG/sd-touch-cal.conf.tmp" "$LOG/sd-touch-cal.conf"
   $BB rm -f "$LOG/sd-touch-cal.missing"
   return 0
  fi
  $BB rm -f "$LOG/sd-touch-cal.conf.tmp"
 fi
 [ -f "$LOG/sd-touch-cal.conf" ] || : > "$LOG/sd-touch-cal.missing"
 return 0
}
mount_local() {
 id=$1; disk=${id%% *}; probe_limit=${2:-20}
 [ "$mounted" = 0 ] && lock_writes && [ "$(find_sd /sys)" = "$id" ] && not_mounted "$disk" || return 1
 $BB blockdev --setro "/dev/$disk" || return 1
 for part in /sys/block/"$disk"/"$disk"p* /sys/block/"$disk"; do
  [ -r "$part/dev" ] || continue
  candidate=/dev/${part##*/}; [ -b "$candidate" ] || continue
  if $BB timeout -s KILL "$probe_limit" $BB mount -t vfat -o ro,nosuid,nodev,noexec "$candidate" "$MP"; then
   mounted=1; mounted_dev=$candidate
   [ "$(find_sd /sys)" = "$id" ] || return 1
   marked=0
   if [ -f "$MP/PD10-LOG.OK" ] && [ "$($BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-LOG.OK")" = PD10-LOG-CARD ]; then marked=1; fi
   sd_touch_cal_stage
   storage_status 'LOCAL FAT RO / MEDIA'
   return 0
  fi
 done
 return 1
}

export_boot_log() {
 [ "$boot_log_attempted" = 0 ] && [ "$mounted" = 1 ] && [ "$marked" = 1 ] && [ -z "$media_pid" ] && [ -r "$LOG/boot-timing.txt" ] || return 0
 [ -f "$MP/PD10-BOOT-LOG.OK" ] && [ "$($BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-BOOT-LOG.OK")" = PD10-BOOT-LOG ] || return 0
 boot_log_attempted=1
 local identity disk cid candidate dev ok backing
 identity=$card; disk=${identity%% *}; cid=${identity#* }; candidate=$mounted_dev; dev=/dev/$disk; ok=0
 [ -b "$dev" ] && [ -b "$candidate" ] && [ "$(find_sd /sys)" = "$identity" ] && gate_locked || return 0
 # Only called in local-owner branch; additionally require the LUN empty.
 if [ -e "$LUN/file" ]; then backing=$(lun_path) || return 0; [ -z "$backing" ] || return 0; fi
 stop_local || return 1
 if [ "$(find_sd /sys)" = "$identity" ] && not_mounted "$disk" &&
    [ -w "$CIDPARAM" ] && [ -w "$PARAM" ] &&
    printf '%s' "$cid" > "$CIDPARAM" && [ "$($BB cat "$CIDPARAM")" = "$cid" ] &&
    [ "$(find_sd /sys)" = "$identity" ] &&
    $BB blockdev --setrw "$dev" && $BB blockdev --setrw "$candidate" &&
    printf '1\n' > "$PARAM" && [ "$(find_sd /sys)" = "$identity" ] &&
    { case "$($BB cat "$PARAM")" in Y|1) true;; *) false;; esac; }; then
  if $BB timeout -s KILL 15 $BB mount -t vfat -o rw,nosuid,nodev,noexec "$candidate" "$MP"; then
   mounted=1; mounted_dev=$candidate
   # Recheck both opt-ins on the actual RW mount. Copy only boot timing,
   # never config, calendar credentials, or unrestricted diagnostics.
   if [ "$(find_sd /sys)" = "$identity" ] &&
      [ "$($BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-LOG.OK")" = PD10-LOG-CARD ] &&
      [ "$($BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-BOOT-LOG.OK")" = PD10-BOOT-LOG ] &&
      $BB timeout -s KILL 15 $BB sh -c '/bin/busybox head -c 65536 "$1" > "$2/PD10-boot.log.tmp" && /bin/busybox mv -f "$2/PD10-boot.log.tmp" "$2/PD10-boot.log"' pd10 "$LOG/boot-timing.txt" "$MP"; then ok=1; fi
   # Do not expose a card to USB if the temporary RW mount cannot close.
   if ! stop_local; then lock_writes || :; storage_status 'BOOT LOG UNMOUNT FAILED / USB NOT EXPORTED'; return 1; fi
  elif ! not_mounted "$disk"; then
   lock_writes || :; storage_status 'BOOT LOG MOUNT STATE UNCERTAIN / USB NOT EXPORTED'; return 1
  fi
 fi
 if [ "$(find_sd /sys)" = "$identity" ]; then
  $BB timeout -s KILL 15 $BB blockdev --flushbufs "$dev" || ok=0
  lock_writes && $BB blockdev --setro "$candidate" && $BB blockdev --setro "$dev" || return 1
 else lock_writes || return 1; return 0; fi
 if [ "$ok" = 1 ]; then msg 'BOOT LOG: PD10-boot.log saved to opted-in SD'; else msg 'BOOT LOG: SD write failed; RAM log retained'; fi
 mount_local "$identity" || return 1
}


# Local-only diagnostics. The SD owner is the only process allowed to enable
# the CID gate or mount FAT RW. All source files below are fixed, RAM-only,
# and must contain no tokens, callbacks or private configuration.
audio_saved_signature=''
audio_next_attempt=0
audio_tools_checked=0
audio_tools_error=''
audio_copy_count=0
# Fixed, controlled text diagnostics only. Never include a token, callback,
# private configuration, full dmesg or an arbitrary path supplied by a client.
audio_log_files='sgx-stage6.txt power.txt power-samples.txt audio-test.txt audio-test-src2-late.txt audio-test-src2-settled.txt audio-test-left.txt audio-test-right.txt audio-hardware-test.txt audio-test-status.txt audio-test-result.txt audio-observation.txt alarm-audio.txt alarm-audio-status.txt spotify-auth.log sgx-probe.txt audio-test-matrix.txt audio-matrix-results.txt audio-test-mp3.txt audio-state.txt audio-status.txt audio-play-summary.txt buttons.txt'
audio_export_status() {
 [ "$($BB cat "$LOG/sd-audio-export.txt" 2>/dev/null)" = "SD AUDIO LOG V3 $*" ] && return 0
 printf 'SD AUDIO LOG V3 %s\n' "$*" > "$LOG/sd-audio-export.tmp" && $BB mv -f "$LOG/sd-audio-export.tmp" "$LOG/sd-audio-export.txt"
}
audio_busybox_ready() {
 local available applet
 if [ "$audio_tools_checked" = 0 ]; then
  audio_tools_checked=1
  if available=$($BB --list 2>/dev/null); then
   for applet in awk blockdev cat head mkdir mount mv readlink rm sh sync timeout umount; do
    case "
$available
" in *"
$applet
"*) ;; *) audio_tools_error="MISSING BUSYBOX APPLET $applet"; break;; esac
   done
  else audio_tools_error='BUSYBOX APPLET LIST UNAVAILABLE'; fi
 fi
 [ -z "$audio_tools_error" ] || { audio_export_status "WAIT $audio_tools_error / RAM LOG RETAINED"; return 1; }
}
audio_disconnected() {
 [ -n "$udc" ] && [ -z "$attached" ] || return 1
 [ "$($BB cat "/sys/class/udc/$udc/state" 2>/dev/null)" = 'not attached' ] || return 1
 # Match the existing physical-disconnect rule. VBUS=3 is valid host power.
 # UDC suspend/reset/enumeration or unreadable link state never allow writes.
 case "$($BB cat /sys/bus/platform/devices/c1210000.usb/usb_link 2>/dev/null)" in
  *'READY=1 VBUS=0 '*|*'READY=1 VBUS=1 '*|*'READY=1 VBUS=2 '*) return 0;; *) return 1;;
 esac
}
audio_lun_empty() {
 [ ! -e "$LUN/file" ] || { local backing; backing=$(lun_path) && [ -z "$backing" ]; }
}
audio_devices_valid() { [ -b "$1" ] && [ -b "$2" ]; }
# The production clock is monotonic. The host test injects a deterministic
# clock, so Android SELinux/procfs restrictions and host uptime are irrelevant.
audio_uptime_seconds() {
 local up rest
 IFS=' ' read -r up rest 2>/dev/null < /proc/uptime || return 1
 up=${up%%.*}
 case "$up" in ''|*[!0-9]*) return 1;; esac
 printf '%s\n' "$up"
}
audio_log_signature() {
 local name content snapshot="$LOG/.sd-audio-snapshot"
 [ ! -L "$snapshot" ] && { [ ! -e "$snapshot" ] || [ -d "$snapshot" ]; } &&
  (umask 077; $BB mkdir -p "$snapshot") || { audio_export_status 'WAIT RAM SNAPSHOT DIRECTORY INVALID'; return 1; }
 for name in $audio_log_files; do
  [ ! -L "$snapshot/$name" ] && { [ ! -e "$snapshot/$name" ] || [ -f "$snapshot/$name" ]; } || {
   audio_export_status "WAIT INVALID RAM SNAPSHOT $name"; return 1;
  }
  if [ ! -e "$LOG/$name" ] && [ ! -L "$LOG/$name" ]; then
   $BB rm -f "$snapshot/$name" || { audio_export_status "WAIT RAM SNAPSHOT REMOVE FAILED $name"; return 1; }
   continue
  fi
  [ -f "$LOG/$name" ] && [ ! -L "$LOG/$name" ] || { audio_export_status "WAIT INVALID RAM LOG $name"; return 1; }
  # The target BusyBox has no cksum applet. Compare bounded literal text in
  # RAM using shell builtins, rather than depending on another hash/stat
  # applet. The final dot preserves trailing newlines in command substitution;
  # filename and length frame each record unambiguously. This is only a change
  # detector for these controlled text logs, never an integrity/auth check.
  content=$($BB timeout -s KILL 5 $BB head -c 65536 "$LOG/$name" && printf '.') || {
   audio_export_status "WAIT RAM LOG READ OR TIMEOUT $name"; return 1;
  }
  # Copy the exact text that was compared, from a private RAM snapshot. A test
  # may truncate/rewrite its live log while SD is being mounted. Copying that
  # live file after remembering its earlier content could leave a partial SD
  # file marked as saved forever when the final text equals the previous test.
  (umask 077; printf '%s' "${content%.}" > "$snapshot/$name") || {
   audio_export_status "WAIT RAM SNAPSHOT WRITE FAILED $name"; return 1;
  }
  printf '%s:%s:%s\n' "$name" "${#content}" "$content"
 done
}
audio_copy_logs() {
 local name count=0 dest="$MP/PD10-Logs" snapshot="$LOG/.sd-audio-snapshot"
 audio_copy_count=0
 [ ! -L "$dest" ] || return 1
 audio_disconnected && audio_lun_empty && $BB timeout -s KILL 5 $BB mkdir -p "$dest" || return 1
 for name in $audio_log_files; do
  [ -e "$snapshot/$name" ] || [ -L "$snapshot/$name" ] || continue
  [ -f "$snapshot/$name" ] && [ ! -L "$snapshot/$name" ] || return 1
  [ ! -L "$dest/$name" ] && { [ ! -e "$dest/$name" ] || [ -f "$dest/$name" ]; } &&
   [ ! -L "$dest/$name.tmp" ] && { [ ! -e "$dest/$name.tmp" ] || [ -f "$dest/$name.tmp" ]; } || return 1
  audio_disconnected && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] || return 1
  # BusyBox on the target: bounded copy plus atomic rename. Never read arbitrary paths.
  $BB timeout -s KILL 15 $BB sh -c '/bin/busybox head -c 65536 "$1" > "$2.tmp" && /bin/busybox mv -f "$2.tmp" "$2"' pd10 "$snapshot/$name" "$dest/$name" || return 1
  count=$((count+1))
 done
 audio_copy_count=$count
 [ "$count" -gt 0 ]
}
export_audio_logs_impl() {
 local signature identity disk cid candidate dev ok=0 reason='write preparation' now
 [ "$mounted" = 1 ] || { audio_export_status 'WAIT SD NOT MOUNTED'; return 0; }
 [ "$marked" = 1 ] || { audio_export_status 'WAIT MARKER PD10-LOG.OK / PD10-LOG-CARD'; return 0; }
 if ! audio_disconnected || ! audio_lun_empty; then
  audio_export_status 'WAIT UNPLUG USB DATA / LUN MUST BE EMPTY'; return 0
 fi
 # Avoid repeatedly stopping media or retrying failed FAT writes every second.
 if ! now=$(audio_uptime_seconds); then
  audio_export_status 'WAIT UPTIME UNAVAILABLE / RAM LOG RETAINED'; return 0
 fi
 case "$now" in ''|*[!0-9]*) audio_export_status 'WAIT INVALID UPTIME / RAM LOG RETAINED'; return 0;; esac
 # Keep the last real failure/status visible during backoff.
 [ "$now" -ge "$audio_next_attempt" ] || { [ -f "$LOG/sd-audio-export.txt" ] || audio_export_status 'WAIT RETRY BACKOFF'; return 0; }
 audio_next_attempt=$((now+15))
 audio_busybox_ready || return 0
 # Inspect at most 64 KiB per whitelisted RAM log every 15 seconds, including failures.
 # Do not keep hashing a growing log or flood stderr once per main-loop tick.
 signature=$(audio_log_signature) || return 0
 [ -n "$signature" ] || { audio_export_status 'WAIT NO TEST LOGS IN RAM'; return 0; }
 [ "$signature" != "$audio_saved_signature" ] || { audio_export_status 'SAVED SD/PD10-Logs / NO NEW LOGS'; return 0; }
 identity=$card; disk=${identity%% *}; cid=${identity#* }; candidate=$mounted_dev; dev=/dev/$disk
 if ! { audio_devices_valid "$dev" "$candidate" && [ "$(find_sd /sys)" = "$identity" ] && gate_locked; }; then
  audio_export_status 'WAIT CARD ID OR WRITE GATE'; return 0
 fi
 audio_export_status 'SAVING / TEMPORARY EXCLUSIVE RW'
 # A busy media worker is not authorization to write. Leave the safe RO
 # mount in place and retry; never force/lazy unmount it for the host.
 if ! stop_local; then audio_export_status 'WAIT MEDIA STOP OR RO UNMOUNT'; return 0; fi
 if audio_disconnected && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] && not_mounted "$disk" &&
    [ -w "$CIDPARAM" ] && [ -w "$PARAM" ] &&
    printf '%s' "$cid" > "$CIDPARAM" && [ "$($BB cat "$CIDPARAM")" = "$cid" ] &&
    [ "$(find_sd /sys)" = "$identity" ] &&
    $BB blockdev --setrw "$dev" && $BB blockdev --setrw "$candidate" &&
    audio_disconnected && audio_lun_empty &&
    printf '1\n' > "$PARAM" && [ "$(find_sd /sys)" = "$identity" ] &&
    { case "$($BB cat "$PARAM")" in Y|1) true;; *) false;; esac; }; then
  reason='FAT RW mount failed'
  if audio_disconnected && audio_lun_empty && $BB timeout -s KILL 15 $BB mount -t vfat -o rw,nosuid,nodev,noexec "$candidate" "$MP"; then
   mounted=1; mounted_dev=$candidate
   reason='card marker changed, USB reconnected or file copy failed'
   if audio_disconnected && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] &&
      [ "$( $BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-LOG.OK")" = PD10-LOG-CARD ] && audio_copy_logs; then ok=1; fi
   # Always finish and sync an in-progress transaction, even if a cable was
   # plugged in. main() cannot attach a LUN until this function has returned.
   $BB timeout -s KILL 45 $BB sync || { ok=0; reason='sync failed'; }
   if ! stop_local; then lock_writes || :; audio_export_status 'ERROR RW UNMOUNT / USB NOT EXPORTED'; return 1; fi
  elif ! not_mounted "$disk"; then
   lock_writes || :; audio_export_status 'ERROR MOUNT STATE UNCERTAIN / USB NOT EXPORTED'; return 1
  fi
 fi
 # Close the write gate on every path after it could have been enabled.
 if [ "$(find_sd /sys)" = "$identity" ]; then
  $BB timeout -s KILL 15 $BB blockdev --flushbufs "$dev" || { ok=0; reason='flush failed'; }
  if ! { lock_writes && $BB blockdev --setro "$candidate" && $BB blockdev --setro "$dev"; }; then
   audio_export_status 'ERROR WRITE GATE OR RO RESTORE / USB NOT EXPORTED'; return 1
  fi
 else lock_writes || return 1; audio_export_status 'CARD CHANGED / RAM LOG RETAINED'; return 0; fi
 if [ "$ok" = 1 ]; then audio_saved_signature=$signature; audio_export_status "SAVED SD/PD10-Logs / $audio_copy_count FILES"; else audio_export_status "RETRY $reason / RAM LOG RETAINED"; fi
 # A reconnected PC takes priority on the next iteration. Do not remount
 # local media in that case, and never attach while the RW mount is open.
 if audio_disconnected; then
  mount_local "$identity" || { audio_export_status 'RETRY RO REMOUNT FAILED'; return 0; }
 fi
 return 0
}

# Per-boot continuous kernel, pstore and non-secret runtime diagnostics export.
# Reuses the exact single-owner SD/USB gate; never copies tokens, WPA secrets or configs.
klog_saved_signature=''
klog_next_attempt=0
klog_copy_count=0
klog_large_files='pstore-previous.txt kernel-boot.log'
klog_diag_files='sgx-stage6.txt sgx-kms.txt vcodec-probe.txt mfv-vdec.txt hang-watch.txt hang-trace.txt wdt-status.txt build-tag.txt runtime-revision.txt boot-timing.txt stages.txt module-load.txt unified.txt unified-load.txt unified-worker.txt driver-status.txt usb-storage.txt usb-storage-worker.txt sd-stage.txt sd-timing.txt sd-health.txt sd-check-status.txt radio-result.txt radio-worker.txt radio-failure.txt radio-load.txt wmt-uart.txt wlan-status.txt wlan-worker.txt wlan-events.txt wlan-supplicant.txt wlan-first-failure.txt smb-log-status.txt home.txt sgx-performance.txt emmc-state.txt rtc.txt rtc-raw.txt sgx-probe.txt'
klog_export_status() {
 [ "$($BB cat "$LOG/sd-kernel-export.txt" 2>/dev/null)" = "SD KERNEL LOG V1 $*" ] && return 0
 printf 'SD KERNEL LOG V1 %s\n' "$*" > "$LOG/sd-kernel-export.tmp" && $BB mv -f "$LOG/sd-kernel-export.tmp" "$LOG/sd-kernel-export.txt"
}
klog_boot_tag() {
 local tag=''
 if [ -f "$LOG/boot-id.txt" ] && [ ! -L "$LOG/boot-id.txt" ]; then
  IFS= read -r tag < "$LOG/boot-id.txt" || tag=''
 fi
 case "$tag" in
  [0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F]) printf '%s\n' "$tag";;
  *) printf 'unknown\n';;
 esac
}
klog_file_limit() {
 case " $klog_large_files " in *" $1 "*) printf '262144\n';; *) printf '65536\n';; esac
}
klog_file_timeout() {
 case " $klog_large_files " in *" $1 "*) printf '45\n';; *) printf '15\n';; esac
}
klog_log_signature() {
 local name limit sig snapshot="$LOG/.sd-klog-snapshot"
 [ ! -L "$snapshot" ] && { [ ! -e "$snapshot" ] || [ -d "$snapshot" ]; } &&
  (umask 077; $BB mkdir -p "$snapshot") || { klog_export_status 'WAIT RAM SNAPSHOT DIRECTORY INVALID'; return 1; }
 for name in $klog_diag_files $klog_large_files; do
  [ ! -L "$snapshot/$name" ] && { [ ! -e "$snapshot/$name" ] || [ -f "$snapshot/$name" ]; } || {
   klog_export_status "WAIT INVALID RAM SNAPSHOT $name"; return 1;
  }
  if [ ! -e "$LOG/$name" ] && [ ! -L "$LOG/$name" ]; then
   $BB rm -f "$snapshot/$name" || { klog_export_status "WAIT RAM SNAPSHOT REMOVE FAILED $name"; return 1; }
   continue
  fi
  [ -f "$LOG/$name" ] && [ ! -L "$LOG/$name" ] || { klog_export_status "WAIT INVALID RAM LOG $name"; return 1; }
  limit=$(klog_file_limit "$name")
  (umask 077; $BB timeout -s KILL 5 $BB head -c "$limit" "$LOG/$name" > "$snapshot/$name") || {
   klog_export_status "WAIT RAM LOG READ OR SNAPSHOT FAILED $name"; return 1;
  }
  sig=$($BB timeout -s KILL 5 $BB awk '{l=length($0); n+=l+1; c++; if (length(h)<2048) h=h substr($0,1,2048-length(h)) "\n"; t=(l>128)?substr($0,l-127):$0} END{printf "%d:%d:%s|%s", n+0, c+0, h, t}' "$snapshot/$name") || {
   klog_export_status "WAIT RAM SNAPSHOT HASH FAILED $name"; return 1;
  }
  printf '%s:%s\n' "$name" "$sig"
 done
}
klog_copy_logs() {
 local name limit tmo count=0 dest="$MP/PD10-Logs" boot_dest="$MP/PD10-Logs/boot-$boot_tag" snapshot="$LOG/.sd-klog-snapshot"
 klog_copy_count=0
 [ ! -L "$dest" ] && [ ! -L "$boot_dest" ] || return 1
 audio_disconnected && audio_lun_empty && $BB timeout -s KILL 5 $BB mkdir -p "$boot_dest" || return 1
 for name in $klog_diag_files $klog_large_files; do
  [ -e "$snapshot/$name" ] || [ -L "$snapshot/$name" ] || continue
  [ -f "$snapshot/$name" ] && [ ! -L "$snapshot/$name" ] || return 1
  [ ! -L "$boot_dest/$name" ] && { [ ! -e "$boot_dest/$name" ] || [ -f "$boot_dest/$name" ]; } &&
   [ ! -L "$boot_dest/$name.tmp" ] && { [ ! -e "$boot_dest/$name.tmp" ] || [ -f "$boot_dest/$name.tmp" ]; } || return 1
  audio_disconnected && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] || return 1
  limit=$(klog_file_limit "$name")
  tmo=$(klog_file_timeout "$name")
  $BB timeout -s KILL "$tmo" $BB sh -c '/bin/busybox head -c "$3" "$1" > "$2.tmp" && /bin/busybox mv -f "$2.tmp" "$2"' pd10 "$snapshot/$name" "$boot_dest/$name" "$limit" || return 1
  count=$((count+1))
 done
 klog_copy_count=$count
 [ "$count" -gt 0 ]
}
export_kernel_logs_impl() {
 local signature boot_tag identity disk cid candidate dev ok=0 reason='write preparation' now
 [ "$mounted" = 1 ] || { klog_export_status 'WAIT SD NOT MOUNTED'; return 0; }
 [ "$marked" = 1 ] || { klog_export_status 'WAIT MARKER PD10-LOG.OK / PD10-LOG-CARD'; return 0; }
 if ! audio_disconnected || ! audio_lun_empty; then
  klog_export_status 'WAIT UNPLUG USB DATA / LUN MUST BE EMPTY'; return 0
 fi
 if ! now=$(audio_uptime_seconds); then
  klog_export_status 'WAIT UPTIME UNAVAILABLE / RAM LOG RETAINED'; return 0
 fi
 case "$now" in ''|*[!0-9]*) klog_export_status 'WAIT INVALID UPTIME / RAM LOG RETAINED'; return 0;; esac
 [ "$now" -ge "$klog_next_attempt" ] || { [ -f "$LOG/sd-kernel-export.txt" ] || klog_export_status 'WAIT RETRY BACKOFF'; return 0; }
 klog_next_attempt=$((now+15))
 audio_busybox_ready || { klog_export_status "WAIT $audio_tools_error / RAM LOG RETAINED"; return 0; }
 signature=$(klog_log_signature) || return 0
 [ -n "$signature" ] || { klog_export_status 'WAIT NO KERNEL LOGS IN RAM'; return 0; }
 boot_tag=$(klog_boot_tag)
 [ "$signature" != "$klog_saved_signature" ] || { klog_export_status "SAVED SD/PD10-Logs/boot-$boot_tag / NO NEW KERNEL LOGS"; return 0; }
 identity=$card; disk=${identity%% *}; cid=${identity#* }; candidate=$mounted_dev; dev=/dev/$disk
 if ! { audio_devices_valid "$dev" "$candidate" && [ "$(find_sd /sys)" = "$identity" ] && gate_locked; }; then
  klog_export_status 'WAIT CARD ID OR WRITE GATE'; return 0
 fi
 klog_export_status 'SAVING / TEMPORARY EXCLUSIVE RW'
 if ! stop_local; then klog_export_status 'WAIT MEDIA STOP OR RO UNMOUNT'; return 0; fi
 if audio_disconnected && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] && not_mounted "$disk" &&
    [ -w "$CIDPARAM" ] && [ -w "$PARAM" ] &&
    printf '%s' "$cid" > "$CIDPARAM" && [ "$($BB cat "$CIDPARAM")" = "$cid" ] &&
    [ "$(find_sd /sys)" = "$identity" ] &&
    $BB blockdev --setrw "$dev" && $BB blockdev --setrw "$candidate" &&
    audio_disconnected && audio_lun_empty &&
    printf '1\n' > "$PARAM" && [ "$(find_sd /sys)" = "$identity" ] &&
    { case "$($BB cat "$PARAM")" in Y|1) true;; *) false;; esac; }; then
  reason='FAT RW mount failed'
  if audio_disconnected && audio_lun_empty && $BB timeout -s KILL 15 $BB mount -t vfat -o rw,nosuid,nodev,noexec "$candidate" "$MP"; then
   mounted=1; mounted_dev=$candidate
   reason='card marker changed, USB reconnected or file copy failed'
   if audio_disconnected && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] &&
      [ "$($BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-LOG.OK")" = PD10-LOG-CARD ] && klog_copy_logs; then ok=1; fi
   $BB timeout -s KILL 45 $BB sync || { ok=0; reason='sync failed'; }
   if ! stop_local; then lock_writes || :; klog_export_status 'ERROR RW UNMOUNT / USB NOT EXPORTED'; return 1; fi
  elif ! not_mounted "$disk"; then
   lock_writes || :; klog_export_status 'ERROR MOUNT STATE UNCERTAIN / USB NOT EXPORTED'; return 1
  fi
 fi
 if [ "$(find_sd /sys)" = "$identity" ]; then
  $BB timeout -s KILL 15 $BB blockdev --flushbufs "$dev" || { ok=0; reason='flush failed'; }
  if ! { lock_writes && $BB blockdev --setro "$candidate" && $BB blockdev --setro "$dev"; }; then
   klog_export_status 'ERROR WRITE GATE OR RO RESTORE / USB NOT EXPORTED'; return 1
  fi
 else lock_writes || return 1; klog_export_status 'CARD CHANGED / RAM LOG RETAINED'; return 0; fi
 if [ "$ok" = 1 ]; then klog_saved_signature=$signature; klog_export_status "SAVED SD/PD10-Logs/boot-$boot_tag / $klog_copy_count FILES"; else klog_export_status "RETRY $reason / RAM LOG RETAINED"; fi
 if audio_disconnected; then
  mount_local "$identity" || { klog_export_status 'RETRY RO REMOUNT FAILED'; return 0; }
 fi
 return 0
}

local_audio_busy() {
 [ -n "${media_pid:-}" ] && kill -0 "$media_pid" 2>/dev/null || return 1
 [ -e "$LOG/audio-toggle" ] || [ -e "$LOG/audio-next" ] ||
  case "$($BB cat "$LOG/audio-state.txt" 2>/dev/null)" in
   WORKER=PLAYING*|WORKER=SCANNING*|WORKER=DECODING*) return 0;; *) return 1;; esac
}
log_export_guard() {
 local fn="$1" rc before="${media_pid:-}"
 : > "$LOG/sd-log-export-pending" || return 1
 if local_audio_busy; then
  $BB rm -f "$LOG/sd-log-export-pending"; return 0
 fi
 if "$fn"; then rc=0; else rc=$?; fi
 if [ -n "$before" ] && [ -z "${media_pid:-}" ]; then preserve_audio_requests=1; fi
 $BB rm -f "$LOG/sd-log-export-pending"
 return "$rc"
}
export_audio_logs() { log_export_guard export_audio_logs_impl; }
export_kernel_logs() { log_export_guard export_kernel_logs_impl; }

# Explicit user-triggered backup of Wi-Fi and Samba config onto a marked SD card.
# Strictly separate from PD10-Logs diagnostic exports; never copies secrets into logs.
# Allows battery/unplugged OR power-only wall charger (VBUS=3 with UDC 'not attached'
# or 'powered', STATE=0 or STATE=2, FADDR=00, empty LUN, and no PC attachment), while rejecting any PC USB host.
sd_cfg_usb_safe() {
 if audio_disconnected; then return 0; fi
 [ -n "$udc" ] && [ -z "$attached" ] || return 1
 case "$($BB cat "/sys/class/udc/$udc/state" 2>/dev/null)" in 'not attached'|powered) ;; *) return 1;; esac
 audio_lun_empty || return 1
 case "$($BB cat /sys/bus/platform/devices/c1210000.usb/usb_link 2>/dev/null)" in
  *'READY=1 VBUS=3 DEVICE=1 '*' STATE=0 '*' FADDR=00 '*|*'READY=1 VBUS=3 DEVICE=1 '*' STATE=2 '*' FADDR=00 '*) return 0;;
  *) return 1;;
 esac
}
sd_cfg_backup_status() {
 [ "$($BB cat "$LOG/sd-config-backup.txt" 2>/dev/null)" = "SD CONFIG BACKUP $*" ] && return 0
 printf 'SD CONFIG BACKUP %s\n' "$*" > "$LOG/sd-config-backup.tmp" && $BB mv -f "$LOG/sd-config-backup.tmp" "$LOG/sd-config-backup.txt"
}
sd_cfg_sanitize_wpa() {
 $BB awk '
 BEGIN { in_net = 0; nets = 0; has_ssid = 0; buf = "" }
 {
  line = $0
  sub(/\r$/, "", line)
  sub(/^[ \t]+/, "", line)
  sub(/[ \t]+$/, "", line)
  if (line == "" || substr(line, 1, 1) == "#") next
  if (!in_net) {
   if (line == "network={" && nets < 8) { in_net = 1; has_ssid = 0; buf = "" }
   next
  }
  if (line == "}") {
   if (has_ssid && buf != "") {
    print "network={"
    printf "%s", buf
    print "}"
    nets++
   }
   in_net = 0; has_ssid = 0; buf = ""
   next
  }
  if ((line ~ /^ssid=[0-9a-fA-F]+$/ && length(line) >= 7 && length(line) <= 69 && (length(line) - 5) % 2 == 0) ||
      (line ~ /^ssid="[ -~]+"$/ && length(line) >= 8 && length(line) <= 39)) {
   has_ssid = 1; buf = buf "\t" line "\n"
  } else if ((line ~ /^psk=[0-9a-fA-F]+$/ && length(line) == 68) ||
             (line ~ /^psk="[ -~]+"$/ && length(line) >= 14 && length(line) <= 69) ||
             line ~ /^key_mgmt=(NONE|WPA-PSK)$/ ||
             line ~ /^scan_ssid=[01]$/ ||
             (line ~ /^priority=[0-9]+$/ && length(line) <= 13) ||
             line ~ /^disabled=[01]$/ ||
             line ~ /^proto=(WPA|RSN|WPA RSN|RSN WPA)$/ ||
             line ~ /^pairwise=(CCMP|TKIP|CCMP TKIP|TKIP CCMP)$/ ||
             line ~ /^group=(CCMP|TKIP|CCMP TKIP|TKIP CCMP)$/) {
   buf = buf "\t" line "\n"
  }
 }'
}
sd_cfg_stage_opt() {
 local snap="$1" src="$2" dst="$3" maxb="$4" sz
 [ -f "$src" ] && [ ! -L "$src" ] || return 0
 sz=$($BB head -c $((maxb + 1)) "$src" 2>/dev/null | $BB awk '{n += length($0) + 1} END {print n + 0}') || sz=0
 case "$sz" in ''|*[!0-9]*) sz=0;; esac
 if [ "$sz" -gt 0 ] && [ "$sz" -le "$maxb" ]; then
  (umask 077; $BB head -c "$maxb" "$src" > "$snap/$dst") && sd_cfg_staged="${sd_cfg_staged} $dst" || return 1
 fi
 return 0
}
sd_cfg_stage_snapshot() {
 local snap="$LOG/.sd-cfg-snapshot" src_settings="${PD10_ETC_SETTINGS:-/etc/nano-home.conf}"
 local src_smb="${PD10_ETC_SMB_SECRET:-/etc/pd10-smb-secret}" src_wpa="${PD10_ETC_WPA_CONF:-/etc/pd10-wpa.conf}"
 local src_smb_photo="${PD10_ETC_SMB_PHOTO_SECRET:-/etc/pd10-smb-photo-secret}"
 local src_ha="${PD10_ETC_HA_TOKEN:-/etc/pd10-ha-token}"
 local src_spotify="${PD10_ETC_SPOTIFY_TOKEN:-/etc/nano-home.spotify-token}"
 local src_webpass="${PD10_ETC_WEB_PASS:-/etc/pd10-web-pass}"
 local src_yt="${PD10_ETC_YT_OAUTH:-/etc/pd10-yt-oauth}"
 local wpa_cand blocks sz
 sd_cfg_staged=''
 $BB rm -rf "$snap"
 [ ! -L "$snap" ] && (umask 077; $BB mkdir -p "$snap") || return 1
 sd_cfg_stage_opt "$snap" "$src_settings" nano-home.conf 8192 || return 1
 sd_cfg_stage_opt "$snap" "$src_smb" pd10-smb-secret 512 || return 1
 sd_cfg_stage_opt "$snap" "$src_smb_photo" pd10-smb-photo-secret 512 || return 1
 sd_cfg_stage_opt "$snap" "$src_ha" pd10-ha-token 512 || return 1
 sd_cfg_stage_opt "$snap" "$src_spotify" pd10-spotify-token 8192 || return 1
 sd_cfg_stage_opt "$snap" "$src_webpass" pd10-web-pass 512 || return 1
 sd_cfg_stage_opt "$snap" "$src_yt" pd10-yt-oauth 4096 || return 1
 for wpa_cand in "$LOG/wpa-ram-profile.conf" "$src_wpa" "$LOG/wpa.conf"; do
  [ -f "$wpa_cand" ] && [ ! -L "$wpa_cand" ] || continue
  sz=$($BB head -c 8193 "$wpa_cand" 2>/dev/null | $BB awk '{n += length($0) + 1} END {print n + 0}') || sz=0
  case "$sz" in ''|*[!0-9]*) sz=0;; esac
  [ "$sz" -gt 0 ] && [ "$sz" -le 8192 ] || continue
  blocks=$(sd_cfg_sanitize_wpa < "$wpa_cand") || blocks=''
  if [ -n "$blocks" ]; then
   (umask 077; printf '%s\n' "$blocks" > "$snap/pd10-wpa.conf") && sd_cfg_staged="${sd_cfg_staged} pd10-wpa.conf" || return 1
   break
  fi
 done
 sd_cfg_staged=${sd_cfg_staged# }
 if [ -n "$sd_cfg_staged" ]; then
  (umask 077; printf 'PD10_VAULT=1\nFILES=%s\n' "$sd_cfg_staged" > "$snap/pd10-vault.db") && sd_cfg_staged="${sd_cfg_staged} pd10-vault.db" || return 1
 fi
 [ -n "$sd_cfg_staged" ]
}
sd_cfg_copy_files() {
 local name count=0 snap="$LOG/.sd-cfg-snapshot" bb_cmd="$BB"
 [ -x "$bb_cmd" ] || bb_cmd=command
 for name in $sd_cfg_staged; do
  [ -f "$snap/$name" ] && [ ! -L "$snap/$name" ] || return 1
  [ ! -L "$MP/$name" ] && { [ ! -e "$MP/$name" ] || [ -f "$MP/$name" ]; } &&
   [ ! -L "$MP/$name.tmp" ] && { [ ! -e "$MP/$name.tmp" ] || [ -f "$MP/$name.tmp" ]; } || return 1
  sd_cfg_usb_safe && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] || return 1
  $BB timeout -s KILL 15 $BB sh -c '"$3" head -c 8192 "$1" > "$2.tmp" && "$3" mv -f "$2.tmp" "$2"' pd10 "$snap/$name" "$MP/$name" "$bb_cmd" || return 1
  count=$((count+1))
 done
 [ "$count" -gt 0 ]
}
backup_sd_config_impl() {
 local identity disk cid candidate dev ok=0 reason='write preparation'
 [ -f "$LOG/sd-config-backup-request" ] && [ ! -L "$LOG/sd-config-backup-request" ] || return 0
 [ "$mounted" = 1 ] || { sd_cfg_backup_status 'WAIT: karta SD nie jest zamontowana'; return 0; }
 [ "$marked" = 1 ] || { sd_cfg_backup_status 'WAIT: wymagany plik PD10-LOG.OK (PD10-LOG-CARD) na SD'; return 0; }
 if ! sd_cfg_usb_safe || ! audio_lun_empty; then
  sd_cfg_backup_status 'WAIT: odłącz kabel USB od PC (LUN musi być pusty)'; return 0
 fi
 audio_busybox_ready || { sd_cfg_backup_status "WAIT: $audio_tools_error"; return 0; }
 if ! sd_cfg_stage_snapshot; then
  $BB rm -rf "$LOG/.sd-cfg-snapshot"
  $BB rm -f "$LOG/sd-config-backup-request"
  sd_cfg_backup_status 'FAIL: brak zapisanych ustawień Wi-Fi lub SMB do zrzutu'
  return 0
 fi
 identity=$card; disk=${identity%% *}; cid=${identity#* }; candidate=$mounted_dev; dev=/dev/$disk
 if ! { audio_devices_valid "$dev" "$candidate" && [ "$(find_sd /sys)" = "$identity" ] && gate_locked; }; then
  $BB rm -rf "$LOG/.sd-cfg-snapshot"
  sd_cfg_backup_status 'WAIT: karta SD lub bramka zapisu niedostępna'; return 0
 fi
 sd_cfg_backup_status 'SAVING: zapisywanie ustawień Wi-Fi/SMB na SD...'
 if ! stop_local; then $BB rm -rf "$LOG/.sd-cfg-snapshot"; sd_cfg_backup_status 'WAIT: zatrzymywanie mediów/odmontowanie RO'; return 0; fi
 if sd_cfg_usb_safe && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] && not_mounted "$disk" &&
    [ -w "$CIDPARAM" ] && [ -w "$PARAM" ] &&
    printf '%s' "$cid" > "$CIDPARAM" && [ "$($BB cat "$CIDPARAM")" = "$cid" ] &&
    [ "$(find_sd /sys)" = "$identity" ] &&
    $BB blockdev --setrw "$dev" && $BB blockdev --setrw "$candidate" &&
    sd_cfg_usb_safe && audio_lun_empty &&
    printf '1\n' > "$PARAM" && [ "$(find_sd /sys)" = "$identity" ] &&
    { case "$($BB cat "$PARAM")" in Y|1) true;; *) false;; esac; }; then
  reason='montowanie FAT RW nie powiodło się'
  if sd_cfg_usb_safe && audio_lun_empty && $BB timeout -s KILL 15 $BB mount -t vfat -o rw,nosuid,nodev,noexec "$candidate" "$MP"; then
   mounted=1; mounted_dev=$candidate
   reason='zmiana karty, podłączenie USB lub błąd zapisu'
   if sd_cfg_usb_safe && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] &&
      [ "$($BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-LOG.OK")" = PD10-LOG-CARD ] && sd_cfg_copy_files; then ok=1; fi
   $BB timeout -s KILL 45 $BB sync || { ok=0; reason='sync failed'; }
   if ! stop_local; then $BB rm -rf "$LOG/.sd-cfg-snapshot"; lock_writes || :; sd_cfg_backup_status 'ERROR: RW UNMOUNT / USB NOT EXPORTED'; return 1; fi
  elif ! not_mounted "$disk"; then
   $BB rm -rf "$LOG/.sd-cfg-snapshot"; lock_writes || :; sd_cfg_backup_status 'ERROR: MOUNT STATE UNCERTAIN / USB NOT EXPORTED'; return 1
  fi
 fi
 $BB rm -rf "$LOG/.sd-cfg-snapshot"
 if [ "$(find_sd /sys)" = "$identity" ]; then
  $BB timeout -s KILL 15 $BB blockdev --flushbufs "$dev" || { ok=0; reason='flush failed'; }
  if ! { lock_writes && $BB blockdev --setro "$candidate" && $BB blockdev --setro "$dev"; }; then
   sd_cfg_backup_status 'ERROR: WRITE GATE OR RO RESTORE / USB NOT EXPORTED'; return 1
  fi
 else lock_writes || return 1; sd_cfg_backup_status 'WAIT: zmieniono kartę SD'; return 0; fi
 if [ "$ok" = 1 ]; then
  $BB rm -f "$LOG/sd-config-backup-request"
  sd_cfg_backup_status "OK: zapisano $sd_cfg_staged"
 else
  sd_cfg_backup_status "RETRY: $reason"
 fi
 if sd_cfg_usb_safe; then
  mount_local "$identity" || { sd_cfg_backup_status 'RETRY: RO REMOUNT FAILED'; return 0; }
 fi
 return 0
}
backup_sd_config() { log_export_guard backup_sd_config_impl; }
sd_touch_cal_status() {
 [ "$($BB cat "$LOG/sd-touch-cal-status.txt" 2>/dev/null)" = "SD TOUCH CAL $*" ] && return 0
 printf 'SD TOUCH CAL %s\n' "$*" > "$LOG/sd-touch-cal-status.tmp" && $BB mv -f "$LOG/sd-touch-cal-status.tmp" "$LOG/sd-touch-cal-status.txt"
}
sd_touch_cal_extract() {
 $BB head -c 257 "$1" 2>/dev/null | $BB awk '
 NR == 1 {
  sub(/\r$/, "")
  if ($0 ~ /^PD10CAL 1 -?[0-9]+(\.[0-9]+)? -?[0-9]+(\.[0-9]+)? -?[0-9]+(\.[0-9]+)? -?[0-9]+(\.[0-9]+)? -?[0-9]+(\.[0-9]+)? -?[0-9]+(\.[0-9]+)?$/) {
   print $0; ok = 1
  }
 }
 NR > 1 { ok = 0; exit 1 }
 END { exit ok ? 0 : 1 }'
}
save_sd_touch_cal_impl() {
 local identity disk cid candidate dev ok=0 reason='write preparation' line cur_line bb_cmd="$BB"
 [ -f "$LOG/touch-cal-save-request" ] && [ ! -L "$LOG/touch-cal-save-request" ] || return 0
 [ "$mounted" = 1 ] || { sd_touch_cal_status 'WAIT: karta SD nie jest zamontowana'; return 0; }
 [ "$marked" = 1 ] || { sd_touch_cal_status 'WAIT: wymagany plik PD10-LOG.OK (PD10-LOG-CARD) na SD'; return 0; }
 if ! sd_cfg_usb_safe || ! audio_lun_empty; then
  sd_touch_cal_status 'WAIT: odłącz kabel USB od PC (LUN musi być pusty)'; return 0
 fi
 audio_busybox_ready || { sd_touch_cal_status "WAIT: $audio_tools_error"; return 0; }
 line=$(sd_touch_cal_extract "$LOG/touch-cal-save-request") || {
  $BB rm -f "$LOG/touch-cal-save-request"
  sd_touch_cal_status 'FAIL: nieprawidłowy format pliku kalibracji'
  return 0
 }
 $BB rm -f "$LOG/.sd-touch-cal.stage"
 if [ -L "$LOG/.sd-touch-cal.stage" ] || ! (umask 077; printf '%s\n' "$line" > "$LOG/.sd-touch-cal.stage"); then
  $BB rm -f "$LOG/.sd-touch-cal.stage"
  sd_touch_cal_status 'RETRY: błąd przygotowania kalibracji w RAM'
  return 0
 fi
 identity=$card; disk=${identity%% *}; cid=${identity#* }; candidate=$mounted_dev; dev=/dev/$disk
 if ! { audio_devices_valid "$dev" "$candidate" && [ "$(find_sd /sys)" = "$identity" ] && gate_locked; }; then
  $BB rm -f "$LOG/.sd-touch-cal.stage"
  sd_touch_cal_status 'WAIT: karta SD lub bramka zapisu niedostępna'; return 0
 fi
 sd_touch_cal_status 'SAVING: zapisywanie pd10-touch-cal.conf na SD...'
 if ! stop_local; then $BB rm -f "$LOG/.sd-touch-cal.stage"; sd_touch_cal_status 'WAIT: zatrzymywanie mediów/odmontowanie RO'; return 0; fi
 [ -x "$bb_cmd" ] || bb_cmd=command
 if sd_cfg_usb_safe && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] && not_mounted "$disk" &&
    [ -w "$CIDPARAM" ] && [ -w "$PARAM" ] &&
    printf '%s' "$cid" > "$CIDPARAM" && [ "$($BB cat "$CIDPARAM")" = "$cid" ] &&
    [ "$(find_sd /sys)" = "$identity" ] &&
    $BB blockdev --setrw "$dev" && $BB blockdev --setrw "$candidate" &&
    sd_cfg_usb_safe && audio_lun_empty &&
    printf '1\n' > "$PARAM" && [ "$(find_sd /sys)" = "$identity" ] &&
    { case "$($BB cat "$PARAM")" in Y|1) true;; *) false;; esac; }; then
  reason='montowanie FAT RW nie powiodło się'
  if sd_cfg_usb_safe && audio_lun_empty && $BB timeout -s KILL 15 $BB mount -t vfat -o rw,nosuid,nodev,noexec "$candidate" "$MP"; then
   mounted=1; mounted_dev=$candidate
   reason='zmiana karty, podłączenie USB lub błąd zapisu'
   if sd_cfg_usb_safe && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] &&
      [ "$($BB timeout -s KILL 5 $BB head -c 64 "$MP/PD10-LOG.OK")" = PD10-LOG-CARD ] &&
      [ ! -L "$MP/pd10-touch-cal.conf" ] && { [ ! -e "$MP/pd10-touch-cal.conf" ] || [ -f "$MP/pd10-touch-cal.conf" ]; } &&
      [ ! -L "$MP/pd10-touch-cal.conf.tmp" ] && { [ ! -e "$MP/pd10-touch-cal.conf.tmp" ] || [ -f "$MP/pd10-touch-cal.conf.tmp" ]; } &&
      $BB timeout -s KILL 15 $BB sh -c '"$3" head -c 256 "$1" > "$2.tmp" && "$3" mv -f "$2.tmp" "$2"' pd10 "$LOG/.sd-touch-cal.stage" "$MP/pd10-touch-cal.conf" "$bb_cmd"; then ok=1; fi
   $BB timeout -s KILL 45 $BB sync || { ok=0; reason='sync failed'; }
   if ! stop_local; then $BB rm -f "$LOG/.sd-touch-cal.stage"; lock_writes || :; sd_touch_cal_status 'ERROR: RW UNMOUNT / USB NOT EXPORTED'; return 1; fi
  elif ! not_mounted "$disk"; then
   $BB rm -f "$LOG/.sd-touch-cal.stage"; lock_writes || :; sd_touch_cal_status 'ERROR: MOUNT STATE UNCERTAIN / USB NOT EXPORTED'; return 1
  fi
 fi
 $BB rm -f "$LOG/.sd-touch-cal.stage"
 if [ "$(find_sd /sys)" = "$identity" ]; then
  $BB timeout -s KILL 15 $BB blockdev --flushbufs "$dev" || { ok=0; reason='flush failed'; }
  if ! { lock_writes && $BB blockdev --setro "$candidate" && $BB blockdev --setro "$dev"; }; then
   sd_touch_cal_status 'ERROR: WRITE GATE OR RO RESTORE / USB NOT EXPORTED'; return 1
  fi
 else lock_writes || return 1; sd_touch_cal_status 'WAIT: zmieniono kartę SD'; return 0; fi
 if [ "$ok" = 1 ]; then
  cur_line=$(sd_touch_cal_extract "$LOG/touch-cal-save-request" 2>/dev/null) || cur_line=''
  if [ "$cur_line" = "$line" ] || [ -z "$cur_line" ]; then $BB rm -f "$LOG/touch-cal-save-request"; fi
  $BB rm -f "$LOG/sd-touch-cal.missing"
  if [ ! -f "$LOG/touch-cal-save-request" ]; then
   printf '%s\n' "$line" > "$LOG/sd-touch-cal.conf.tmp" && $BB mv -f "$LOG/sd-touch-cal.conf.tmp" "$LOG/sd-touch-cal.conf" || :
  fi
  sd_touch_cal_status 'OK: zapisano pd10-touch-cal.conf'
 else
  sd_touch_cal_status "RETRY: $reason"
 fi
 if sd_cfg_usb_safe; then
  mount_local "$identity" || { sd_touch_cal_status 'RETRY: RO REMOUNT FAILED'; return 0; }
 fi
 return 0
}
save_sd_touch_cal() { log_export_guard save_sd_touch_cal_impl; }
# SD card health monitoring & check/repair (exclusive SD owner).
# Read-only verification keeps the CID write gate locked and works on any SD card.
# Repair opens the CID gate ONLY when USB is physically disconnected, LUN is empty,
# filesystem is unmounted, and fsck.fat/dosfsck is present.
sd_auto_check_next=0
sd_last_err_count=0
sd_health_seeded=0
sd_health_write() {
 printf 'STATUS=%s\nDEV=%s\nFS=%s\nDIRTY=%s\nIO_ERR=%s\nFAT_ERR=%s\nMOUNT=%s\nDETAIL=%s\n' \
  "$1" "$2" "$3" "$4" "$5" "$6" "$7" "$8" > "$LOG/sd-health.tmp" &&
  $BB mv -f "$LOG/sd-health.tmp" "$LOG/sd-health.txt"
}
sd_check_status() {
 printf '%s\n' "$*" > "$LOG/sd-check-status.tmp" && $BB mv -f "$LOG/sd-check-status.tmp" "$LOG/sd-check-status.txt"
}
sd_find_fsck() {
 if [ -n "${SD_FSCK_BIN:-}" ] && [ -x "$SD_FSCK_BIN" ]; then printf '%s\n' "$SD_FSCK_BIN"; return 0; fi
 for p in /sbin/fsck.fat /usr/sbin/fsck.fat /bin/fsck.fat /sbin/dosfsck /usr/sbin/dosfsck /sbin/fsck.vfat; do
  [ -x "$p" ] && { printf '%s\n' "$p"; return 0; }
 done
 return 1
}
sd_dmesg_err_counts() {
 local src_out
 if [ -n "${SD_DMESG_FILE:-}" ] && [ -r "$SD_DMESG_FILE" ]; then
  src_out=$($BB cat "$SD_DMESG_FILE" 2>/dev/null)
 else
  src_out=$($BB timeout -s KILL 5 $BB dmesg 2>/dev/null)
 fi
 printf '%s\n' "$src_out" | $BB awk '
  BEGIN { fat = 0; io = 0 }
  /FAT-fs.*(error|dirty|corrupt|invalid|panic|read-only|Volume was not properly unmounted)/ { fat++; next }
  /(mmcblk[0-9]+|pd10-msdc).*(I\/O error|blk_update_request|error -[0-9]+|CRC|timeout|corrupt)/ { io++ }
  END { printf "%d %d\n", fat + 0, io + 0 }'
}
sd_bpb_inspect() {
 local target=$1 hex
 hex=$($BB timeout -s KILL 10 $BB dd if="$target" bs=512 count=1 2>/dev/null | $BB od -An -tx1 -v 2>/dev/null) || {
  printf 'UNKNOWN 0 0\n'; return 1
 }
 printf '%s\n' "$hex" | $BB awk '
  { for (i = 1; i <= NF; i++) b[++n] = tolower($i) }
  END {
   if (n < 512) { print "UNKNOWN 0 0"; exit 1 }
   if (b[511] != "55" || b[512] != "aa") { print "NONFAT 0 0"; exit 0 }
   if (b[12] != "00" || b[13] != "02") { print "NONFAT 0 0"; exit 0 }
   fat16_sz = (b[23] != "00" || b[24] != "00")
   fs = "FAT16"
   dirty = 0
   if (!fat16_sz && b[83] == "46" && b[84] == "41" && b[85] == "54" && b[86] == "33" && b[87] == "32") {
    fs = "FAT32"
    # FAT32 BS_Reserved1 is byte offset 65 (1-based index 66): bit0=dirty, bit1=io_err
    if (b[66] != "00") dirty = 1
   } else if (b[55] == "46" && b[56] == "41" && b[57] == "54") {
    fs = "FAT16"
    # FAT16 BS_Reserved1 is byte offset 37 (1-based index 38)
    if (b[38] != "00") dirty = 1
   } else if (!fat16_sz && (b[37] != "00" || b[38] != "00" || b[39] != "00" || b[40] != "00")) {
    fs = "FAT32"
    if (b[66] != "00") dirty = 1
   } else {
    print "NONFAT 0 0"; exit 0
   }
   printf "%s %d 1\n", fs, dirty
  }'
}
sd_check_candidate_dev() {
 local disk=$1 part cand
 if [ -n "$mounted_dev" ] && [ -e "$mounted_dev" ]; then printf '%s\n' "$mounted_dev"; return 0; fi
 for part in /sys/block/"$disk"/"$disk"p* /sys/block/"$disk"; do
  [ -r "$part/dev" ] || continue
  cand=/dev/${part##*/}
  [ -b "$cand" ] && { printf '%s\n' "$cand"; return 0; }
 done
 printf '/dev/%s\n' "$disk"
}
sd_check_verify_ro() {
 local target=$1 mount_st=$2 fs='UNKNOWN' dirty=0 bpb_ok=0 fat0=0 io0=0 fat1=0 io1=0 read_ok=1 fsck_bin='' fsck_rc=0 status='OK' detail='Karta SD sprawna (odczyt RO OK)'
 read -r fat0 io0 <<EOF
$(sd_dmesg_err_counts)
EOF
 read -r fs dirty bpb_ok <<EOF
$(sd_bpb_inspect "$target" 2>/dev/null || printf 'UNKNOWN 0 0\n')
EOF
 if ! $BB timeout -s KILL 15 $BB dd if="$target" of=/dev/null bs=65536 count=64 2>/dev/null; then
  read_ok=0
 fi
 read -r fat1 io1 <<EOF
$(sd_dmesg_err_counts)
EOF
 if fsck_bin=$(sd_find_fsck); then
  $BB timeout -s KILL 25 "$fsck_bin" -n "$target" > "$LOG/.sd-fsck.out" 2>&1
  fsck_rc=$?
 fi
 if [ "$read_ok" = 0 ] || [ "$io1" -gt "$io0" ]; then
  status='ERROR'
  detail="Błąd odczytu bloków SD (I/O error, dmesg=$io1)"
 elif [ "$bpb_ok" = 0 ]; then
  status='ERROR'
  detail="Nieprawidłowy sektor rozruchowy FAT ($fs) na $target"
 elif [ "$fsck_rc" -ne 0 ]; then
  status='ERROR'
  detail="fsck.fat zgłosił błędy systemu plików (rc=$fsck_rc)"
 elif [ "$mount_st" = 'FAILED' ]; then
  status='ERROR'
  detail="Montowanie FAT nie powiodło się ($fs, dirty=$dirty)"
 elif [ "$dirty" = 1 ] || [ "$fat1" -gt 0 ] || [ "$io1" -gt 0 ]; then
  status='WARN'
  if [ "$dirty" = 1 ]; then
   detail="Wykryto flagę dirty bit ($fs) — zalecane sprawdzenie/naprawa"
  else
   detail="Kernel zgłosił ostrzeżenia FAT/MMC (FAT=$fat1 IO=$io1)"
  fi
 else
  status='OK'
  detail="Karta SD OK ($fs, czysty BPB, 4 MiB odczyt OK, 0 błędów)"
 fi
 sd_health_write "$status" "$target" "$fs" "$dirty" "$io1" "$fat1" "$mount_st" "$detail"
 sd_check_status "$status: $detail"
 [ "$status" = 'OK' ]
}
sd_check_extract_req() {
 [ -f "$1" ] && [ ! -L "$1" ] || return 1
 local mode
 mode=$($BB head -c 32 "$1" 2>/dev/null | $BB tr -d '\r\n') || return 1
 case "$mode" in verify|repair) printf '%s\n' "$mode"; return 0;; *) return 1;; esac
}
sd_check_process_impl() {
 local req_mode='' auto_trigger=0 fat_e=0 io_e=0 tot_e=0 now=0 identity disk cid candidate dev fsck_bin='' rc=0
 if [ -e "$LOG/sd-check-request" ] || [ -L "$LOG/sd-check-request" ]; then
  if ! req_mode=$(sd_check_extract_req "$LOG/sd-check-request"); then
   $BB rm -f "$LOG/sd-check-request"
   sd_check_status 'FAIL: nieprawidłowe żądanie sprawdzenia SD'
   return 0
  fi
 fi
 read -r fat_e io_e <<EOF
$(sd_dmesg_err_counts)
EOF
 tot_e=$((fat_e + io_e))
 if [ -z "$req_mode" ]; then
  now=$(audio_uptime_seconds 2>/dev/null || printf '0')
  if [ "$mounted" = 0 ] && [ "$now" -ge "$sd_auto_check_next" ]; then
   auto_trigger=1; req_mode='verify'; sd_auto_check_next=$((now + 120))
  elif [ "$tot_e" -gt "$sd_last_err_count" ] && [ "$now" -ge "$sd_auto_check_next" ]; then
   auto_trigger=1; req_mode='verify'; sd_auto_check_next=$((now + 120))
  elif [ "$sd_health_seeded" = 0 ] && [ "$mounted" = 1 ]; then
   sd_health_seeded=1; sd_last_err_count=$tot_e
   if [ "$tot_e" -gt 0 ]; then
    sd_health_write 'WARN' "$mounted_dev" 'VFAT' '0' "$io_e" "$fat_e" 'RO' "Wykryto błędy FAT/MMC w dmesg (FAT=$fat_e IO=$io_e)"
   else
    sd_health_write 'OK' "$mounted_dev" 'VFAT' '0' '0' '0' 'RO' 'Karta SD zamontowana RO (brak błędów)'
   fi
   return 0
  else
   return 0
  fi
 fi
 sd_last_err_count=$tot_e
 identity=$card; disk=${identity%% *}; cid=${identity#* }; dev=/dev/$disk
 candidate=$(sd_check_candidate_dev "$disk")
 if [ "$req_mode" = 'verify' ]; then
  [ "$auto_trigger" = 1 ] || $BB rm -f "$LOG/sd-check-request"
  if ! { [ -b "$candidate" ] && [ "$(find_sd /sys)" = "$identity" ] && gate_locked; }; then
   sd_check_status 'WAIT: karta SD niedostępna lub bramka zapisu otwarta'
   return 0
  fi
  sd_check_status 'CHECKING: sprawdzanie karty SD (tylko do odczytu)...'
  local m_st='RO'
  [ "$mounted" = 1 ] || m_st='FAILED'
  sd_check_verify_ro "$candidate" "$m_st" || :
  sd_health_seeded=1
  return 0
 fi
 # Repair path: strictly requires disconnected USB, empty LUN, and fsck.fat/dosfsck.
 if ! sd_cfg_usb_safe || ! audio_lun_empty; then
  sd_check_status 'WAIT: odłącz kabel USB od PC aby naprawić kartę SD'
  return 0
 fi
 $BB rm -f "$LOG/sd-check-request"
 if ! fsck_bin=$(sd_find_fsck); then
  sd_check_status 'CHECKING: brak fsck.fat — wykonuję pełną weryfikację RO...'
  local m_st='RO'; [ "$mounted" = 1 ] || m_st='FAILED'
  if sd_check_verify_ro "$candidate" "$m_st"; then
   sd_check_status 'OK: karta SD nie wymaga naprawy (brak błędów FAT/I/O)'
  else
   sd_check_status 'WARN: wykryto błędy — brak fsck.fat w obrazie; napraw kartę na PC (fsck.fat/chkdsk)'
  fi
  return 0
 fi
 if ! { [ -b "$dev" ] && [ -b "$candidate" ] && [ "$(find_sd /sys)" = "$identity" ] && gate_locked; }; then
  sd_check_status 'WAIT: karta SD lub bramka zapisu niedostępna'
  return 0
 fi
 sd_check_status 'REPAIRING: zatrzymywanie mediów i uruchamianie fsck.fat -a...'
 if ! stop_local; then
  sd_check_status 'WAIT: nie udało się odmontować karty SD do naprawy'
  return 0
 fi
 if sd_cfg_usb_safe && audio_lun_empty && [ "$(find_sd /sys)" = "$identity" ] && not_mounted "$disk" &&
    [ -w "$CIDPARAM" ] && [ -w "$PARAM" ] &&
    printf '%s' "$cid" > "$CIDPARAM" && [ "$($BB cat "$CIDPARAM")" = "$cid" ] &&
    [ "$(find_sd /sys)" = "$identity" ] &&
    $BB blockdev --setrw "$dev" && $BB blockdev --setrw "$candidate" &&
    sd_cfg_usb_safe && audio_lun_empty &&
    printf '1\n' > "$PARAM" && [ "$(find_sd /sys)" = "$identity" ] &&
    { case "$($BB cat "$PARAM")" in Y|1) true;; *) false;; esac; }; then
  $BB timeout -s KILL 120 "$fsck_bin" -a -w "$candidate" > "$LOG/.sd-fsck.out" 2>&1
  rc=$?
  $BB timeout -s KILL 15 $BB blockdev --flushbufs "$dev" || rc=99
 else
  rc=98
 fi
 if [ "$(find_sd /sys)" = "$identity" ]; then
  if ! { lock_writes && $BB blockdev --setro "$candidate" && $BB blockdev --setro "$dev"; }; then
   sd_check_status 'ERROR: nie udało się przywrócić blokady RO karty SD'
   return 1
  fi
 else
  lock_writes || return 1
  sd_check_status 'WAIT: karta SD została wyjęta podczas naprawy'
  return 0
 fi
 if sd_cfg_usb_safe; then
  mount_local "$identity" || :
 fi
 local m_post='FAILED'; [ "$mounted" = 1 ] && m_post='RO'
 sd_check_verify_ro "$candidate" "$m_post" || :
 if [ "$rc" = 0 ] || [ "$rc" = 1 ]; then
  sd_check_status "OK: fsck.fat zakończony (rc=$rc), karta zamontowana $m_post"
 else
  sd_check_status "ERROR: naprawa fsck.fat nie powiodła się (rc=$rc)"
 fi
 return 0
}
sd_check_process() { log_export_guard sd_check_process_impl; }
start_local() {
 [ "$mounted" = 1 ] && [ -z "$media_pid" ] || return 0
 $BB rm -f "$LOG/media-stop" "$LOG/audio-list.tmp" "$LOG/sd-log-export-pending"
 if [ "${preserve_audio_requests:-0}" != 1 ]; then $BB rm -f "$LOG/audio-toggle" "$LOG/audio-next"; fi
 preserve_audio_requests=0
 PD10_SD_BENCH_DEV="$mounted_dev" $BB sh /bin/pd10-media-worker.sh >> "$LOG/media-worker.txt" 2>&1 & media_pid=$!
}
stop_local() {
 # Signal the media worker and wait for every child to finish. Never use
 # lazy unmount. If a hardware operation wedges, leave USB LUN empty.
 if [ -n "$media_pid" ]; then
  : > "$LOG/media-stop"
  n=0
  while kill -0 "$media_pid" 2>/dev/null; do
   [ "$n" -lt 12 ] || { storage_status 'MEDIA BUSY / USB NOT EXPORTED'; return 1; }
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
# USB setup is independent from MSDC, card detection, FAT and media. It is
# the sole writer of the gadget configuration, and never opens a block device.
UDC_ROOT=/sys/class/udc
find_udc() {
 result=''
 for u in "$UDC_ROOT"/*; do
  [ -r "$u/state" ] || continue
  case "$($BB readlink -f "$u")" in */c1210000.usb/*) ;; *) continue;; esac
  [ -z "$result" ] || return 1
  result=${u##*/}
 done
 [ -n "$result" ] || return 1
 printf '%s\n' "$result"
}
gadget_stage() {
 printf '%s\n' "$*" > "$LOG/usb-gadget-stage.tmp" && $BB mv "$LOG/usb-gadget-stage.tmp" "$LOG/usb-gadget-stage.txt"
}
gadget_publish() {
 printf '%s %s\n' "$1" "$2" > "$LOG/usb-gadget-ready.tmp" && $BB mv "$LOG/usb-gadget-ready.tmp" "$LOG/usb-gadget-ready"
}
gadget_bind() {
 printf '%s\n' "$1" > "$G/UDC" && [ "$($BB cat "$G/UDC")" = "$1" ]
}
gadget_init_once() {
 udc=$1
 gadget_stage "SETUP ACM ($udc)"
 setup_acm || { gadget_stage 'ERROR SETUP ACM'; return 1; }
 gadget_stage 'SETUP MASS (empty LUN)'
 if setup_mass; then
  gadget_stage 'BIND COMPOSITE'
  if gadget_bind "$udc"; then
   gadget_stage "BOUND COMPOSITE ($udc)"
   gadget_publish "$udc" 1; return $?
  fi
 fi
 # Only remove the mass interface if the gadget is still unbound.
 # Never disconnect a working gadget or alter an attached backing disk.
 bound=$($BB cat "$G/UDC") || { gadget_stage 'ERROR UDC READBACK'; return 1; }
 [ -z "$bound" ] || { gadget_stage 'ERROR INCONSISTENT UDC'; return 1; }
 $BB rm -f "$G/configs/c.1/mass_storage.sd" || { gadget_stage 'ERROR MASS CLEANUP'; return 1; }
 gadget_stage 'BIND ACM FALLBACK'
 if gadget_bind "$udc"; then
  gadget_stage "BOUND ACM ONLY ($udc)"
  gadget_publish "$udc" 0; return $?
 fi
 gadget_stage 'ERROR BIND ACM'; return 1
}
gadget_worker() {
 gadget_stage 'WAIT UDC'
 while :; do
  udc=$(find_udc) && break
  $BB sleep 2
 done
 # In its own process: if configfs blocks, PID1, SD and the renderer can
 # continue; do not make competing bind/unbind attempts against a stuck UDC.
 gadget_init_once "$udc"
}
main() {
 # This worker alone controls the SD LUN backing file and local mounts.
 # Lack of SD must never prevent CDC ACM from being registered.
 storage_status 'WAITING FOR SD'
 audio_export_status 'READY / waiting for disconnected SD and test logs'
 while ! lock_writes; do
  storage_status 'SD GATE WAIT / NO EXPORT'
  $BB sleep 3
 done
 msg 'waiting for gadget or external SD'
 udc=''; mass=0
 attached=''; tried=''; powered_ticks=0
 while :; do
  if [ -z "$udc" ] && [ -r "$LOG/usb-gadget-ready" ]; then
   read -r candidate capable < "$LOG/usb-gadget-ready" || candidate=''
   case "$capable" in 0|1) ;; *) candidate='';; esac
   if [ -n "$candidate" ] && [ "$(find_udc)" = "$candidate" ]; then
    udc=$candidate; mass=$capable
    [ "$mass" = 1 ] && msg 'composite bound; waiting for external SD' || msg 'ACM only; local media'
   fi
  fi
  state='no udc'
  [ -z "$udc" ] || state=$($BB cat "/sys/class/udc/$udc/state" 2>/dev/null)
  id=$(find_sd /sys) || id=''
  if [ -n "$attached" ]; then
   current=$(lun_path) || { $BB sleep 3; continue; }
   link=$($BB cat /sys/bus/platform/devices/c1210000.usb/usb_link 2>/dev/null)
   disconnected=0
   # Suspended/reset/enumerating are not physical disconnects.
   case "$link" in *'READY=1 VBUS=0 '*|*'READY=1 VBUS=1 '*|*'READY=1 VBUS=2 '*) [ "$state" = 'not attached' ] && disconnected=1;; esac
   if [ -z "$current" ] || [ "$id" != "$attached" ] || [ "$disconnected" = 1 ]; then
    if ! reclaim; then msg 'eject pending; do not remove card'; $BB sleep 3; continue; fi
    local_after_eject=0
    if [ "$attached_confirmed" = 1 ] && [ -z "$current" ] && [ "$id" = "$attached" ] && [ "$disconnected" = 0 ]; then local_after_eject=1; fi
    msg 'SD reclaimed; local media RO'; attached=''; attached_confirmed=0
    # The host may have moved/deleted old exported logs. Recreate the current
    # snapshot after the next physical disconnect, even if RAM did not change.
    audio_saved_signature=''; audio_next_attempt=0; klog_saved_signature=''; klog_next_attempt=0
    [ "$disconnected" = 0 ] || tried=''
   else
    if [ -f "$LOG/sd-config-backup-request" ] && [ ! -L "$LOG/sd-config-backup-request" ]; then
     sd_cfg_backup_status 'WAIT: odłącz kabel USB od PC'
    fi
    if [ -f "$LOG/touch-cal-save-request" ] && [ ! -L "$LOG/touch-cal-save-request" ]; then
     sd_touch_cal_status 'WAIT: odłącz kabel USB od PC'
    fi
    if [ -f "$LOG/sd-check-request" ] && [ ! -L "$LOG/sd-check-request" ]; then
     sd_check_status 'WAIT: odłącz kabel USB od PC'
    fi
    $BB sleep 2; continue
   fi
  fi
  if [ "$id" != "$card" ]; then
   stop_local || { $BB sleep 2; continue; }
   lock_writes || return 1
   card=$id; marked=0; boot_log_attempted=0; audio_saved_signature=''; audio_next_attempt=0; klog_saved_signature=''; klog_next_attempt=0; sd_health_seeded=0; sd_auto_check_next=0; tried=''; local_after_eject=0; attached_confirmed=0
   $BB rm -f "$SLIDES/current.ppm" "$SLIDES/pending.ppm"
  fi
  [ -n "$card" ] || { storage_status 'NO SD CARD'; audio_status 'No SD card'; photo_status 'No SD card'; sd_health_write 'NO_CARD' 'none' 'NONE' '0' '0' '0' 'NONE' 'Brak karty SD w slocie'; if [ -f "$LOG/sd-config-backup-request" ] && [ ! -L "$LOG/sd-config-backup-request" ]; then sd_cfg_backup_status 'WAIT: włóż kartę SD z plikiem PD10-LOG.OK'; fi; if [ -f "$LOG/touch-cal-save-request" ] && [ ! -L "$LOG/touch-cal-save-request" ]; then sd_touch_cal_status 'WAIT: włóż kartę SD z plikiem PD10-LOG.OK'; fi; if [ -f "$LOG/sd-check-request" ] && [ ! -L "$LOG/sd-check-request" ]; then $BB rm -f "$LOG/sd-check-request"; sd_check_status 'WAIT: włóż kartę SD do slotu'; fi; $BB sleep 2; continue; }
  if [ "$state" = 'not attached' ]; then
   link=$($BB cat /sys/bus/platform/devices/c1210000.usb/usb_link 2>/dev/null)
   case "$link" in *'READY=1 VBUS=0 '*|*'READY=1 VBUS=1 '*|*'READY=1 VBUS=2 '*) tried=''; local_after_eject=0; attached_confirmed=0;; esac
  fi
  # PC ownership has priority. No media scan is started before export.
  # Probe the RW marker briefly only when no previous local mount exists.
  # A non-FAT or slow filesystem can still be exported read-only.
  if [ "$mass" = 1 ] && [ "$state" = configured ] && [ "$tried" != "$card" ]; then
   # A previous eject session cannot authorize local scans after a later
   # failed export. Pending cleanup is not a confirmed PC attachment either.
   local_after_eject=0; attached_confirmed=0
   storage_status 'PC REQUEST / HANDOVER'
   if [ "$mounted" = 0 ]; then marked=0; mount_local "$card" 4 || :; fi
   # For RW, require exact legacy opt-in marker on this dedicated FAT card.
   mode=RO; [ "$marked" = 0 ] || mode=RW
   stop_local || { $BB sleep 2; continue; }
   tried=$card
   if attach "$card" "$mode"; then
    attached=$card; attached_confirmed=1; msg "SD $mode exported: /dev/${card%% *} (host mount not verified)"
    storage_status "PC OWNER / $mode"; audio_status 'Eject SD on PC for local media'
    photo_status 'Eject SD on PC to load photos; RAM photo retained'
    sd_health_write 'USB_PC' "/dev/${card%% *}" 'USB' '0' '0' '0' 'USB' "Karta oddana do PC ($mode) — wysuń na PC aby sprawdzić"
   else
    # An attach failure may have opened a LUN. Do not mount locally until
    # it is definitely empty and the write gate is locked again.
    attached=$card
    if reclaim; then attached=''; msg 'SD export failed; ACM retained'; else msg 'SD export cleanup pending'; fi
   fi
  elif [ "$mass" = 1 ] && ! local_media_allowed "$state" "$local_after_eject"; then
   # Do not restart media scans following a failed export while PC remains connected.
   storage_status 'PC WAIT / NO LOCAL SCAN'
  else
   if [ "$state" = powered ]; then
    powered_ticks=$((powered_ticks + 1))
   else
    powered_ticks=0
   fi
   case "$state" in
    powered)
     if [ "$powered_ticks" -le 3 ] || ! sd_cfg_usb_safe; then
      [ -z "$media_pid" ] || : > "$LOG/media-stop"
      storage_status 'USB ENUMERATION / MEDIA PAUSED'; $BB sleep 1; continue
     fi;;
    default|addressed)
     [ -z "$media_pid" ] || : > "$LOG/media-stop"
     storage_status 'USB ENUMERATION / MEDIA PAUSED'; $BB sleep 1; continue;;
   esac
   if [ "$mounted" = 0 ]; then
    if ! mount_local "$card"; then
     storage_status 'FAT MOUNT FAILED'
     sd_check_process || { storage_status 'SD CHECK CLEANUP FAILED / USB NOT EXPORTED'; return 1; }
     $BB sleep 5; continue
    fi
   fi
   if [ -n "$media_pid" ] && ! kill -0 "$media_pid" 2>/dev/null; then wait "$media_pid" 2>/dev/null || :; media_pid=''; fi
   sd_check_process || { storage_status 'SD CHECK CLEANUP FAILED / USB NOT EXPORTED'; return 1; }
   export_boot_log || { storage_status 'BOOT LOG CLEANUP FAILED / USB NOT EXPORTED'; return 1; }
   export_audio_logs || { storage_status 'AUDIO LOG CLEANUP FAILED / USB NOT EXPORTED'; return 1; }
   export_kernel_logs || { storage_status 'KERNEL LOG CLEANUP FAILED / USB NOT EXPORTED'; return 1; }
   backup_sd_config || { storage_status 'CONFIG BACKUP CLEANUP FAILED / USB NOT EXPORTED'; return 1; }
   save_sd_touch_cal || { storage_status 'TOUCH CAL CLEANUP FAILED / USB NOT EXPORTED'; return 1; }
   start_local
  fi
  $BB sleep 1
 done
}
case "${1:-}" in
 --library) ;;
 --gadget-only) gadget_worker;;
 '') main;;
 *) exit 2;;
esac
