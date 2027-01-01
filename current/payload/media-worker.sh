#!/bin/busybox sh
# Runs only while storage-owner has mounted SD read-only. No card writes.
BB=/bin/busybox
MEDIA=/bin/pd10-media
PCM=/dev/snd/pcmC0D0p
LOG=/run/pd10
SLIDES=$LOG/slides
ROOT=/mnt/logcard
stopfile=$LOG/media-stop
status() { printf '%s\n' "$*" > "$LOG/audio-status.tmp"; $BB mv -f "$LOG/audio-status.tmp" "$LOG/audio-status.txt"; }
playpid=''
active_pid=''
# The actual decoder/dd is the tracked child, not an orphaned timeout wrapper.
# Cancellation never authorizes an unmount until the child is reaped.
stop_active() {
 [ -n "$active_pid" ] || return 0
 kill -TERM "$active_pid" 2>/dev/null || :
 $BB sleep 1
 if kill -0 "$active_pid" 2>/dev/null; then kill -KILL "$active_pid" 2>/dev/null || :; fi
 wait "$active_pid" 2>/dev/null || :; active_pid=''
}
run_media() {
 limit=$1; shift; elapsed=0
 [ ! -e "$stopfile" ] || return 125
 "$@" & active_pid=$!
 while kill -0 "$active_pid" 2>/dev/null; do
  if [ -e "$stopfile" ]; then stop_active; return 125; fi
  if [ "$elapsed" -ge "$limit" ]; then stop_active; return 124; fi
  $BB sleep 1; elapsed=$((elapsed+1))
 done
 wait "$active_pid"; rc=$?; active_pid=''; return "$rc"
}
stop_audio() {
 if [ -n "$playpid" ]; then
  kill -TERM "$playpid" 2>/dev/null || :
  # The worker may wait in D state. Parent refuses USB export until it exits.
  wait "$playpid" 2>/dev/null || :; playpid=''
 fi
}
trap 'stop_active; stop_audio; exit 0' TERM INT
# Status files contain bounded state, never file paths or card contents.
photo_status() { printf '%s\n' "$*" > "$LOG/photo-status.tmp"; $BB mv -f "$LOG/photo-status.tmp" "$LOG/photo-status.txt"; }
photo_state() {
 frame=0; [ ! -f "$SLIDES/current.ppm" ] || frame=1
 printf 'WORKER=%s SEEN=%s DECODED=%s FAILED=%s FRAME=%s FORMAT=%s LAST_ERROR=%s\n' \
  "$1" "$photo_seen" "$photo_decoded" "$photo_failed" "$frame" "$photo_format" "$photo_error" > "$LOG/photo-state.tmp"
 $BB mv -f "$LOG/photo-state.tmp" "$LOG/photo-state.txt"
}
audio_state() {
 printf 'WORKER=%s FILES=%s DECODE=%s PCM=%s\n' "$1" "$audio_files" "$audio_decode" "$audio_pcm" > "$LOG/audio-state.tmp"
 $BB mv -f "$LOG/audio-state.tmp" "$LOG/audio-state.txt"
}
media_name_ok() {
 [ -f "$1" ] && [ ! -L "$1" ] && [ "${#1}" -lt 1024 ] || return 1
 # Lists are newline-delimited. Reject a name that cannot be represented.
 case "$1" in *'
'*) return 1;; esac
}
scan_audio_dir() {
 local dir="$1" depth="$2" f
 [ "$depth" -le 8 ] && [ -d "$dir" ] && [ ! -L "$dir" ] || return 0
 for f in "$dir"/*.[mM][pP]3; do
  [ ! -e "$stopfile" ] || return 125
  media_name_ok "$f" || continue
  [ "$audio_files" -lt 128 ] || return 0
  audio_files=$((audio_files+1)); printf '%s\n' "$f" >> "$LOG/audio-list.tmp" || return 1
 done
 for f in "$dir"/*; do
  [ ! -e "$stopfile" ] || return 125
  [ "$audio_files" -lt 128 ] && [ "$audio_dirs" -lt 512 ] || return 0
  [ -d "$f" ] && [ ! -L "$f" ] || continue
  [ "${f##*/}" != PD10-Logs ] || continue
  audio_dirs=$((audio_dirs+1))
  scan_audio_dir "$f" "$((depth+1))" || return $?
 done
 return 0
}
scan_audio() {
 audio_files=0; audio_dirs=0; : > "$LOG/audio-list.tmp" || return 1
 scan_audio_dir "$ROOT" 0 || return $?
 $BB mv -f "$LOG/audio-list.tmp" "$LOG/audio-list.txt"
}
# Run a single real decoder; failed and cancelled files never replace the last
# complete RAM frame. A corrupt file is skipped so later good files still show.
try_photo() {
 src=$1; photo_seen=$((photo_seen+1)); photo_status 'Loading photo from SD'; photo_state DECODING
 $BB rm -f "$SLIDES/pending.ppm"
 run_media 90 "$MEDIA" photo "$src" "$SLIDES/pending.ppm" > "$LOG/photo-copy.tmp" 2>&1
 photo_rc=$?
 $BB head -c 4096 "$LOG/photo-copy.tmp" > "$LOG/photo-copy.txt"
 $BB rm -f "$LOG/photo-copy.tmp"
 if [ -e "$stopfile" ] || [ "$photo_rc" = 125 ]; then
  $BB rm -f "$SLIDES/pending.ppm"; photo_error=cancelled; photo_state PAUSED; return 125
 fi
 if [ "$photo_rc" = 0 ] && [ -f "$SLIDES/pending.ppm" ] && [ "$($BB stat -c %s "$SLIDES/pending.ppm")" = 1843216 ]; then
  if $BB mv -f "$SLIDES/pending.ppm" "$SLIDES/current.ppm"; then
   photo_decoded=$((photo_decoded+1)); photo_error=none
   photo_format=$($BB awk '/^PHOTO FORMAT=(JPEG|PNG|PPM) / {split($2,a,"=");print a[2];exit}' "$LOG/photo-copy.txt")
   case "$photo_format" in JPEG|PNG|PPM) ;; *) photo_format=unknown;; esac
   photo_status "Photo ready ($photo_format)"; photo_state READY; return 0
  fi
  photo_error=publish
 else
  case "$photo_rc" in 124) photo_error=timeout;; *) photo_error=decode;; esac
 fi
 $BB rm -f "$SLIDES/pending.ppm"; photo_failed=$((photo_failed+1)); photo_state SKIPPED
 photo_status "Photo skipped ($photo_error)"; return 1
}
# The network process never opens the SD mount. Copy bounded files into RAM
# only inside the current SD owner, with run_media cancellation and reaping.
NET_CACHE=${PD10_NET_CACHE:-/run/pd10-net}
net_copy() {
 [ -f "$NET_CACHE/.active" ] && media_name_ok "$1" || return 1
 ncs=$($BB stat -c %s "$1") || return 1
 case "$ncs" in ''|*[!0-9]*) return 1;; esac
 [ "$ncs" -gt 0 ] && [ "$ncs" -le "$3" ] || return 1
 $BB rm -f "$NET_CACHE/$2.pending"
 if run_media 120 "$BB" cp "$1" "$NET_CACHE/$2.pending" && [ ! -e "$stopfile" ] && [ "$($BB stat -c %s "$NET_CACHE/$2.pending")" = "$ncs" ]; then
  $BB chmod 0600 "$NET_CACHE/$2.pending" && $BB mv -f "$NET_CACHE/$2.pending" "$NET_CACHE/$2" && return 0
 fi
 $BB rm -f "$NET_CACHE/$2.pending"; return 1
}
net_stage_calendar() {
 [ -f "$NET_CACHE/.active" ] || return 0
 for nc in "$ROOT/TabletOS-calendar/calendar.ics" "$ROOT/calendar.ics"; do
  if net_copy "$nc" calendar.ics 524288; then break; fi
 done
 [ -f "$NET_CACHE/nano-home.conf" ] || net_copy "$ROOT/nano-home.conf" nano-home.conf 8192 || :
 [ -f "$NET_CACHE/pd10-smb-secret" ] || net_copy "$ROOT/pd10-smb-secret" pd10-smb-secret 512 || :
 [ -f "$NET_CACHE/pd10-smb-photo-secret" ] || net_copy "$ROOT/pd10-smb-photo-secret" pd10-smb-photo-secret 512 || :
 [ -f "$NET_CACHE/pd10-ha-token" ] || net_copy "$ROOT/pd10-ha-token" pd10-ha-token 512 || :
 [ -f "$NET_CACHE/pd10-spotify-token" ] || net_copy "$ROOT/pd10-spotify-token" pd10-spotify-token 8192 || :
 [ -f "$NET_CACHE/pd10-web-pass" ] || net_copy "$ROOT/pd10-web-pass" pd10-web-pass 512 || :
 [ -f "$NET_CACHE/pd10-wpa.conf" ] || net_copy "$ROOT/pd10-wpa.conf" pd10-wpa.conf 8192 || :
 [ -f "$NET_CACHE/pd10-vault.db" ] || net_copy "$ROOT/pd10-vault.db" pd10-vault.db 2048 || :
 [ -f "$NET_CACHE/pd10-yt-oauth" ] || net_copy "$ROOT/pd10-yt-oauth" pd10-yt-oauth 4096 || :
}
net_stage_track() {
 [ -f "$NET_CACHE/.active" ] || return 0
 nt=$($BB cat "$LOG/cast-track" 2>/dev/null) || nt=1
 case "$nt" in ''|*[!0-9]*) return 0;; esac
 [ "$nt" -ge 1 ] && [ "$nt" -le 128 ] || return 0
 [ "$nt" != "$net_last" ] || return 0
 net_last=$nt; nf=$($BB sed -n "${nt}p" "$LOG/audio-list.txt")
 printf 'CAST CACHE loading track %s\n' "$nt" > "$LOG/cast-cache.txt"
 $BB rm -f "$NET_CACHE/track"
 if [ -n "$nf" ] && net_copy "$nf" music.mp3 16777216; then
  printf '%s\n' "$nt" > "$NET_CACHE/track.tmp"; $BB mv -f "$NET_CACHE/track.tmp" "$NET_CACHE/track"
  printf 'CAST CACHE ready track %s\n' "$nt" > "$LOG/cast-cache.txt"
 else
  printf 'CAST CACHE unavailable track %s (missing, too large or cancelled)\n' "$nt" > "$LOG/cast-cache.txt"
 fi
}
audio_loop() {
 idx=1; playing=0; ap=''; active_pid=''; audio_files=0; audio_decode=none; audio_pcm=missing
 trap 'stop_active; if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; fi; audio_state PAUSED; exit 0' TERM INT
 status 'Searching SD media'; audio_state SCANNING
 scan_audio || { audio_state PAUSED; return; }
 net_last=0; net_stage_calendar; net_stage_track
 [ ! -c "$PCM" ] || audio_pcm=present
 if [ "$audio_files" -gt 0 ]; then
  first=$($BB head -n1 "$LOG/audio-list.txt")
  status 'Checking MP3 decoder'; audio_state DECODING
  if run_media 35 "$MEDIA" mp3-test "$first" > "$LOG/audio-decode.txt" 2>&1; then
   audio_decode=pass
   if [ "$audio_pcm" = present ]; then status 'MP3 decoded - tap PLAY'; else status 'MP3 ready / no ALSA output'; fi
  else
   probe_rc=$?
   case "$probe_rc" in
    125|130) audio_decode=cancelled; status 'SD media paused'; audio_state PAUSED; return 0;;
    124) audio_decode=timeout; status 'MP3 decode timeout';;
    *) audio_decode=failed; status 'MP3 decode failed';;
   esac
  fi
 else status 'No MP3 files on SD'; fi
 audio_state READY
 while [ ! -e "$stopfile" ]; do
  # Stop a normal player before any SD caching work when the alarm rings.
  if [ -e "$LOG/alarm-pcm-priority" ]; then
   if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; ap=''; fi
   if [ "$playing" = 1 ]; then playing=0; status 'Local audio paused for alarm'; audio_state STOPPED; fi
   # Do not start a second PCM client while an alarm owns it.
   $BB rm -f "$LOG/audio-toggle" "$LOG/audio-next"
   $BB sleep 1; continue
  fi
  net_stage_track
  if [ -e "$LOG/sd-benchmark-request" ] && [ -n "${PD10_SD_BENCH_DEV:-}" ] && [ -b "$PD10_SD_BENCH_DEV" ]; then
   $BB rm -f "$LOG/sd-benchmark-request"
   if run_media 45 /bin/nano-net --bench "$PD10_SD_BENCH_DEV" SD > "$LOG/sd-benchmark.tmp" 2>&1; then :; else
    printf 'SD benchmark failed or cancelled\n' >> "$LOG/sd-benchmark.tmp"
   fi
   $BB mv -f "$LOG/sd-benchmark.tmp" "$LOG/sd-benchmark.txt"
  fi
  # An exporter that already acquired its intent marker owns the transition.
  if [ -e "$LOG/sd-log-export-pending" ] && [ "$playing" = 0 ]; then
   $BB sleep 1; continue
  fi
  if [ -e "$LOG/audio-toggle" ]; then
   if [ "$playing" = 0 ]; then
    audio_state PLAYING
    if [ -e "$LOG/sd-log-export-pending" ]; then audio_state READY; $BB sleep 1; continue; fi
   fi
   $BB rm -f "$LOG/audio-toggle"
   if [ "$playing" = 1 ]; then playing=0; if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; ap=''; fi; status 'Local audio stopped'; audio_state STOPPED
   else playing=1; fi
  fi
  if [ -e "$LOG/audio-next" ]; then
   $BB rm -f "$LOG/audio-next"; idx=$((idx+1))
   if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; ap=''; fi
  fi
  if [ -n "$ap" ] && ! kill -0 "$ap" 2>/dev/null; then
   wait "$ap"; rc=$?; ap=''
   printf 'MP3_RESULT=%s\n' "$rc" > "$LOG/audio-play-summary.tmp"
   $BB mv -f "$LOG/audio-play-summary.tmp" "$LOG/audio-play-summary.txt"
   if [ "$rc" = 0 ]; then idx=$((idx+1)); elif [ "$rc" = 75 ] || { [ "$rc" = 130 ] && [ -e "$LOG/alarm-pcm-priority" ]; }; then playing=0; status 'Local audio paused: PCM busy/alarm priority'; audio_state STOPPED; else playing=0; case "$rc" in 2) status 'MP3 file unavailable';; 3) status 'MP3 decoder/format failed';; 4) status 'ALSA device unavailable';; 5) status 'PCM transfer failed';; 6) status 'PCM setup failed';; *) status "MP3 playback failed ($rc)";; esac; audio_state FAILED; fi
  fi
  if [ "$playing" = 1 ] && [ -z "$ap" ]; then
   f=$($BB sed -n "${idx}p" "$LOG/audio-list.txt")
   if [ -z "$f" ]; then idx=1; f=$($BB sed -n '1p' "$LOG/audio-list.txt"); fi
   if [ -z "$f" ] || ! media_name_ok "$f"; then status 'No MP3 files on SD'; playing=0; audio_state EMPTY
   elif [ ! -c "$PCM" ]; then audio_pcm=missing; status 'MP3 ready / no ALSA output'; playing=0; audio_state NO_PCM
   else audio_pcm=present; status 'Submitting MP3 to ALSA'; audio_state PLAYING; "$MEDIA" mp3-play "$f" > "$LOG/audio-play.txt" 2>&1 & ap=$!; fi
  fi
  $BB sleep 1
 done
 if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; fi
 audio_state PAUSED
}
main() {
 $BB mkdir -p "$SLIDES"
 photo_seen=0; photo_decoded=0; photo_failed=0; photo_format=none; photo_error=none
 photo_status 'Searching SD photos'; photo_state SCANNING
 # MP3 probing must not delay the first photo by up to 35 seconds.
 audio_loop & playpid=$!
 while [ ! -e "$stopfile" ]; do
  if [ -e "$LOG/smb-photo-active" ]; then
   $BB sleep 3
   continue
  fi
  shown=0; photo_seen=0; photo_decoded=0; photo_failed=0; photo_error=none
  for dir in "$ROOT" "$ROOT/DCIM" "$ROOT/DCIM/Camera" "$ROOT/Pictures" "$ROOT/TabletOS-photos"; do
   [ -d "$dir" ] || continue
   for src in "$dir"/*.[jJ][pP][gG] "$dir"/*.[jJ][pP][eE][gG] "$dir"/*.[pP][nN][gG] "$dir"/*.[pP][pP][mM]; do
    [ ! -e "$stopfile" ] && [ ! -e "$LOG/smb-photo-active" ] || break 2
    media_name_ok "$src" || continue
    [ "$photo_seen" -lt 128 ] || break 2
    if try_photo "$src"; then
     shown=1; tick=0
     while [ "$tick" -lt 30 ]; do
      [ ! -e "$stopfile" ] && [ ! -e "$LOG/smb-photo-active" ] || break 3
      if [ -e "$LOG/photo-next" ]; then $BB rm -f "$LOG/photo-next"; break; fi
      tick=$((tick+1)); $BB sleep 1
     done
    fi
   done
  done
  if [ "$shown" = 0 ] && [ ! -e "$LOG/smb-photo-active" ]; then
   if [ "$photo_seen" = 0 ]; then photo_status 'No JPG / PNG / PPM files on SD'; photo_state EMPTY
   else photo_status 'Photos could not be decoded'; photo_state FAILED; fi
   $BB sleep 3
  fi
 done
 photo_state PAUSED; photo_status 'SD media paused; last photo kept in RAM'
 # No process reading SD may survive the ownership handover.
 wait "$playpid" 2>/dev/null || :; playpid=''
}
case "${1:-}" in
 --library) ;;
 '') main;;
 *) exit 2;;
esac
