#!/bin/busybox sh
# Runs only while storage-owner has mounted SD read-only. No card writes.
BB=/bin/busybox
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
status 'Searching SD media'
# Bound work per scan; only root, conventional folders and prior photo folder.
# Shell globs preserve spaces and cannot execute names; no recursive walk.
scanned=0
for pattern in "$ROOT" "$ROOT/Music" "$ROOT/TabletOS-audio"; do
 [ -d "$pattern" ] || continue
 for f in "$pattern"/*.[mM][pP]3; do
  [ ! -e "$stopfile" ] || exit 0
  [ -f "$f" ] || continue
  [ "$scanned" -lt 128 ] || break 2
  scanned=$((scanned+1))
  printf '%s\n' "$f" >> "$LOG/audio-list.tmp"
 done
done
# FAT names cannot contain newline; reject non-absolute / overlong names anyway.
[ -f "$LOG/audio-list.tmp" ] || : > "$LOG/audio-list.tmp"
$BB head -n 128 "$LOG/audio-list.tmp" > "$LOG/audio-list.txt"
$BB rm -f "$LOG/audio-list.tmp"
if [ -s "$LOG/audio-list.txt" ]; then
 status 'Local MP3 ready - tap PLAY'
 first=$($BB head -n1 "$LOG/audio-list.txt")
 if run_media 35 /bin/pd10-media mp3-test "$first" > "$LOG/audio-decode.txt" 2>&1; then
  status 'MP3 decoded - tap PLAY'
 else status 'MP3 decode failed / timeout'; fi
else status 'No MP3 files on SD'; fi
[ ! -e "$stopfile" ] || exit 0
# Playback sub-worker is a separate process, so slide decoding never blocks it.
audio_loop() {
 idx=1; playing=0; ap='';
 trap 'if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; fi; exit 0' TERM INT
 while [ ! -e "$stopfile" ]; do
  if [ -e "$LOG/audio-toggle" ]; then
   $BB rm -f "$LOG/audio-toggle"
   if [ "$playing" = 1 ]; then playing=0; if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; ap=''; fi; status 'Local audio stopped'
   else playing=1; fi
  fi
  if [ -e "$LOG/audio-next" ]; then
   $BB rm -f "$LOG/audio-next"; idx=$((idx+1));
   if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; ap=''; fi
  fi
  if [ -n "$ap" ] && ! kill -0 "$ap" 2>/dev/null; then
   wait "$ap"; rc=$?; ap=''
   if [ "$rc" = 0 ]; then idx=$((idx+1)); else playing=0; status "Audio unavailable (PCM error $rc)"; fi
  fi
  if [ "$playing" = 1 ] && [ -z "$ap" ]; then
   f=$($BB sed -n "${idx}p" "$LOG/audio-list.txt")
   if [ -z "$f" ]; then idx=1; f=$($BB sed -n '1p' "$LOG/audio-list.txt"); fi
   if [ -z "$f" ] || [ ! -f "$f" ]; then status 'No MP3 files on SD'; playing=0
   elif [ ! -c /dev/snd/pcmC0D0p ]; then status 'MP3 ready / no ALSA output'; playing=0
   else status "Playing: ${f##*/}"; /bin/pd10-media mp3-play "$f" > "$LOG/audio-play.txt" 2>&1 & ap=$!; fi
  fi
  $BB sleep 1
 done
 if [ -n "$ap" ]; then kill -TERM "$ap" 2>/dev/null || :; wait "$ap" 2>/dev/null || :; fi
}
audio_loop & playpid=$!
while [ ! -e "$stopfile" ]; do
 shown=0; seen=0
 for dir in "$ROOT" "$ROOT/DCIM" "$ROOT/Pictures" "$ROOT/TabletOS-photos"; do
  [ -d "$dir" ] || continue
  for src in "$dir"/*.[jJ][pP][gG] "$dir"/*.[jJ][pP][eE][gG] "$dir"/*.ppm; do
   [ ! -e "$stopfile" ] || break 2
   [ -f "$src" ] || continue
   seen=$((seen+1)); [ "$seen" -le 128 ] || break 2
   $BB rm -f "$SLIDES/pending.ppm"
   case "$src" in
    *.ppm) if [ "$($BB stat -c %s "$src")" = 1843216 ]; then run_media 60 $BB dd if="$src" of="$SLIDES/pending.ppm" bs=4096 count=451 2>> "$LOG/photo-copy.txt"; fi;;
    *) run_media 90 /bin/pd10-media jpeg "$src" "$SLIDES/pending.ppm" 2>> "$LOG/photo-copy.txt";;
   esac
   [ ! -e "$stopfile" ] || break 2
   if [ -f "$SLIDES/pending.ppm" ] && [ "$($BB stat -c %s "$SLIDES/pending.ppm")" = 1843216 ]; then
    $BB mv -f "$SLIDES/pending.ppm" "$SLIDES/current.ppm"; shown=1
    for tick in $($BB seq 1 30); do
     [ ! -e "$stopfile" ] || break 3
     if [ -e "$LOG/photo-next" ]; then $BB rm -f "$LOG/photo-next"; break; fi
     $BB sleep 1
    done
   else $BB rm -f "$SLIDES/pending.ppm"; fi
  done
 done
 [ "$shown" = 1 ] || $BB sleep 3
done
# No process reading SD may survive the ownership handover.
wait "$playpid" 2>/dev/null || :; playpid=''
