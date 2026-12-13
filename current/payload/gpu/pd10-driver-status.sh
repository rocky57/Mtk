#!/bin/busybox sh
# SPDX-License-Identifier: GPL-2.0-only
# Passive inventory. No MMIO, insmod, EGL initialisation or GPU commands.
# A loaded module, render node or shared library is never a rendering PASS.
set -eu
root=${PD10_STATUS_ROOT:-}
case "$root" in ''|/*) ;; *) printf 'PD10_STATUS_ROOT must be absolute\n' >&2; exit 2;; esac
root=${root%/}
bb() {
 if [ -x /bin/busybox ]; then /bin/busybox "$@"; else "$@"; fi
}
present_module() { [ -d "$root/sys/module/$1" ]; }
present_char() { [ -c "$root$1" ]; }
read_field() {
 # All reads honour the fixture root. Never fall back to the host's /proc.
 [ -r "$root$1" ] || return 0
 bb awk -v pattern="$2" 'NR==1 {if ($1 ~ pattern) print $1; exit}' "$root$1" 2>/dev/null || :
}
printf 'FORMAT=PD10_DRIVER_STATUS_V1\n'
printf 'SCOPE=PASSIVE_CURRENT_BOOT\n'
# This report may be replayed by CDC long after the snapshot was taken.
# Raw taint is a bitmask, not a diagnosis of a single driver or failure.
boot_id=$(read_field /proc/sys/kernel/random/boot_id '^[0-9a-fA-F-]+$')
[ "${#boot_id}" = 36 ] || boot_id=''
uptime=$(read_field /proc/uptime '^[0-9]+([.][0-9]+)?$')
taint=$(read_field /proc/sys/kernel/tainted '^[0-9]+$')
printf 'BOOT_ID=%s\nSNAPSHOT_UPTIME_SECONDS=%s\nKERNEL_TAINT_RAW=%s\n' "${boot_id:-UNAVAILABLE}" "${uptime:-UNAVAILABLE}" "${taint:-UNAVAILABLE}"
wlan_state=ABSENT
if present_module wlan_mt6620; then
 wlan_state=$(read_field /sys/module/wlan_mt6620/initstate '^(coming|live|going)$')
 wlan_state=${wlan_state:-UNAVAILABLE}
fi
printf 'WLAN_MODULE_INITSTATE=%s\n' "$wlan_state"
bt_requested=UNAVAILABLE
if [ -d "$root/sys/firmware/devicetree/base/chosen" ]; then
 bt_requested=0
 [ ! -e "$root/sys/firmware/devicetree/base/chosen/yecon,bt-hci" ] || bt_requested=1
fi
printf 'BT_HCI_REQUESTED=%s\n' "$bt_requested"
if present_char /dev/fb0; then
 printf 'FRAMEBUFFER_2D=CHARACTER_DEVICE_PRESENT\n'
else
 printf 'FRAMEBUFFER_2D=DEVICE_ABSENT\n'
fi
g2d=DEVICE_ABSENT
if present_char /dev/pd10-g2d; then
 g2d=DEVICE_PRESENT_UNTESTED
 # /run/pd10 is fresh RAM state each boot. These messages are emitted by
 # Nano Home only after the driver's actual COPY/BLEND pixel readback.
 if bb grep -Fqx 'HOME G2D capabilities copy=PASS blend=PASS' "$root/run/pd10/home.txt" 2>/dev/null; then
  g2d=READBACK_VERIFIED_COPY_BLEND
 elif bb grep -Fqx 'HOME G2D capabilities copy=PASS blend=NO' "$root/run/pd10/home.txt" 2>/dev/null; then
  g2d=READBACK_VERIFIED_COPY
 fi
fi
printf 'G2D_2D=%s\n' "$g2d"
sgx_module=0; sgx_node=0; egl=0; gles=0; renders=0
present_module pvrsrvkm && sgx_module=1
present_char /dev/pvrsrvkm && sgx_node=1
for dir in /lib /usr/lib /usr/local/lib /lib/arm-linux-gnueabihf /usr/lib/arm-linux-gnueabihf /system/lib /system/lib/egl /system/vendor/lib /system/vendor/lib/egl /vendor/lib /vendor/lib/egl; do
 for f in "$root$dir"/libEGL*.so*; do
  [ -f "$f" ] && [ -s "$f" ] && egl=1
 done
 for f in "$root$dir"/libGLESv2*.so*; do
  [ -f "$f" ] && [ -s "$f" ] && gles=1
 done
done
for f in "$root"/dev/dri/renderD*; do
 [ -c "$f" ] && renders=$((renders+1))
done
printf 'SGX_KERNEL_MODULE_PRESENT=%s\nSGX_DEVICE_PRESENT=%s\nDRM_RENDER_NODES=%s\n' "$sgx_module" "$sgx_node" "$renders"
printf 'EGL_LIBRARY_FILES_PRESENT=%s\nGLES_LIBRARY_FILES_PRESENT=%s\n' "$egl" "$gles"
printf 'LIBRARY_SEARCH=STANDARD_ARMHF_AND_ANDROID_LIBRARY_DIRECTORIES\n'
if [ "$sgx_module" = 0 ] || [ "$sgx_node" = 0 ]; then
 printf 'GPU_3D=UNAVAILABLE_MISSING_SGX_KERNEL_INTERFACE\n'
elif [ "$egl" = 0 ] || [ "$gles" = 0 ]; then
 printf 'GPU_3D=UNAVAILABLE_MISSING_EGL_GLES\n'
else
 printf 'GPU_3D=UNVERIFIED_KERNEL_USERSPACE_ABI_AND_RENDERING\n'
fi
printf 'GPU_3D_TEST=NOT_RUN\n'
printf 'GPU_3D_NOTE=G2D_2D_and_module_presence_do_not_prove_OpenGL_ES_rendering\n'

# Driver binding is separate from functional validation. Names come from
# the board Device Tree; no inferred power/voltage writes are performed.
for spec in \
 clock:c100000c.clock-controller \
 gpio:c0005000.gpio \
 sd:c1230000.mmc \
 emmc:c1220000.mmc \
 sdio:c1240000.mmc \
 g2d:c20c5000.g2d \
 usb:c1210000.usb \
 usb_phy:c1260800.phy \
 camera_id:c1013000.camera-probe \
 audio_diag:c2071000.audio-diag \
 keypad:c100e000.keypad \
 auxadc:c1006000.auxadc \
 watchdog:c0000000.watchdog; do
 key=${spec%%:*}; dev=${spec#*:}
 link="$root/sys/bus/platform/devices/$dev/driver"
 if [ -L "$link" ]; then
  driver=$(bb readlink "$link")
  printf 'BIND_%s=BOUND:%s\n' "$key" "${driver##*/}"
 else
  printf 'BIND_%s=UNBOUND_OR_DISABLED\n' "$key"
 fi
done
for spec in bma250:0018 charger_ncp1851:0036 touch_gt827:005d pmic_mt6329:0060; do
 key=${spec%%:*}; addr=${spec#*:}; found=0
 for dev in "$root"/sys/bus/i2c/devices/*-"$addr"; do
  if [ -L "$dev/driver" ]; then
   driver=$(bb readlink "$dev/driver")
   printf 'BIND_%s=BOUND:%s\n' "$key" "${driver##*/}"
   found=1
  fi
 done
 [ "$found" = 1 ] || printf 'BIND_%s=UNBOUND_OR_DISABLED\n' "$key"
done
rtc=0; iio=0; pcm=0; hci=0
for f in "$root"/sys/class/rtc/rtc*; do [ ! -e "$f" ] || rtc=$((rtc+1)); done
for f in "$root"/sys/bus/iio/devices/iio:device*; do [ ! -e "$f" ] || iio=$((iio+1)); done
for f in "$root"/dev/snd/pcmC*D*p; do [ ! -c "$f" ] || pcm=$((pcm+1)); done
for f in "$root"/sys/class/bluetooth/hci*; do [ ! -e "$f" ] || hci=$((hci+1)); done
printf 'RTC_CLASS_DEVICES=%s\nIIO_DEVICES=%s\nALSA_PLAYBACK_DEVICES=%s\nHCI_DEVICES=%s\n' "$rtc" "$iio" "$pcm" "$hci"
# Audio has three independent stages: a playback-capable image, a probed
# native module, and a PCM character device. The diagnostic module intentionally
# registers no ALSA card; its silent DMA test must never imply speaker output.
audio_native_file=0; audio_diag_file=0; audio_diag_loaded=0; audio_player_pcm=0
[ ! -s "$root/lib/pd10/pd10-audio-native.ko" ] || audio_native_file=1
[ ! -s "$root/lib/pd10/pd10-audio-diag.ko" ] || audio_diag_file=1
present_module pd10_audio_diag && audio_diag_loaded=1
present_char /dev/snd/pcmC0D0p && audio_player_pcm=1
audio_native_state=ABSENT
if present_module pd10_audio_native; then
 audio_native_state=$(read_field /sys/module/pd10_audio_native/initstate '^(coming|live|going)$')
 audio_native_state=${audio_native_state:-UNAVAILABLE}
fi
printf 'AUDIO_NATIVE_MODULE_FILE_PRESENT=%s\nAUDIO_NATIVE_MODULE_INITSTATE=%s\n' "$audio_native_file" "$audio_native_state"
printf 'AUDIO_DIAG_MODULE_FILE_PRESENT=%s\nAUDIO_DIAG_MODULE_LOADED=%s\nAUDIO_PLAYER_PCM_PRESENT=%s\n' "$audio_diag_file" "$audio_diag_loaded" "$audio_player_pcm"
if [ "$audio_player_pcm" = 1 ]; then
 audio_output=PCM_DEVICE_PRESENT_PLAYBACK_UNVERIFIED
elif [ "$pcm" != 0 ]; then
 audio_output=OTHER_PCM_PRESENT_PLAYER_DEVICE_ABSENT
elif [ "$audio_native_state" != ABSENT ]; then
 audio_output=UNAVAILABLE_NATIVE_MODULE_WITHOUT_PCM_DEVICE
elif [ "$audio_native_file" = 1 ]; then
 audio_output=UNAVAILABLE_NATIVE_MODULE_NOT_LOADED
else
 audio_output=UNAVAILABLE_NATIVE_PLAYBACK_NOT_PACKAGED
fi
printf 'AUDIO_OUTPUT=%s\nAUDIO_OUTPUT_TEST=NOT_RUN\n' "$audio_output"
printf 'AUDIO_NOTE=Silent_DMA_progress_and_MP3_decode_do_not_prove_speaker_output\n'
printf 'FUNCTIONAL_STATUS=See_stage_specific_tests_not_binding_counts\n'
