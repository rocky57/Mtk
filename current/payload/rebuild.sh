#!/usr/bin/env bash
set -Eeuo pipefail
export LC_ALL=C ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
export KBUILD_BUILD_TIMESTAMP="Thu Jan 1 00:00:00 UTC 1970" KBUILD_BUILD_USER=tabletos KBUILD_BUILD_HOST=pd10 KBUILD_BUILD_VERSION=1
: "${PD10_CACHE_KEY:?missing kernel cache identity}"
image_mode=${PD10_IMAGE_MODE:-emmc}
case "$image_mode" in emmc|recovery) ;; *) echo 'Invalid image mode' >&2; exit 2;; esac
cd /work
p=/work/patch-v31.2-unified
base=/work/out-v30.11
runtime_revision=$(<"$p/runtime-version")
[[ "$runtime_revision" =~ ^v[0-9]+\.[0-9]+$ ]] || { echo 'Invalid runtime-version source' >&2; exit 2; }
build_tag=${PD10_BUILD_TAG:-local}
[[ "$build_tag" =~ ^[A-Za-z0-9._-]{1,32}$ ]] || { echo 'Invalid PD10_BUILD_TAG' >&2; exit 2; }
printf '%s\n' "$build_tag" > "$p/build-tag"
jobs=${JOBS:-4}; [[ $jobs =~ ^[1-9][0-9]*$ ]]
export PD10_WLAN_STACK=1
audio_mode=${PD10_AUDIO_NATIVE:-source}
case "$audio_mode" in
 auto|source|live|0)
  audio_args=(--select "$audio_mode")
  [[ -z ${PD10_STOCK_AUDIO:-} ]] || audio_args+=(--capture "$PD10_STOCK_AUDIO")
  PD10_AUDIO_NATIVE=$(python3 "$p/native/resolve-audio.py" /work "$p" "${audio_args[@]}")
  export PD10_AUDIO_NATIVE
  ;;
 1)
  PD10_AUDIO_NATIVE=1
  if [[ -n ${PD10_STOCK_AUDIO:-} ]]; then PD10_AUDIO_NATIVE=$(python3 "$p/native/resolve-audio.py" /work "$p" --select live --capture "$PD10_STOCK_AUDIO"); fi
  export PD10_AUDIO_NATIVE ;;
 *) echo 'PD10_AUDIO_NATIVE must be source, auto, live, 0, or 1' >&2; exit 2;;
esac
audio_profile_kind=$(python3 "$p/native/resolve-audio.py" /work "$p" --describe)
audio_pcm_ready=$(python3 "$p/native/resolve-audio.py" /work "$p" --pcm-ready)
if [[ "$PD10_AUDIO_NATIVE" == 0 ]]; then
 [[ "$audio_profile_kind" == DIAGNOSTIC_ONLY ]]
 echo 'WARNING: native audio is disabled; offline audible alarm is NOT guaranteed.' >&2
else
 [[ "$audio_profile_kind" == SOURCE_DERIVED_UNVERIFIED || "$audio_profile_kind" == LIVE_CAPTURE_VALIDATED_OUTPUT_UNVERIFIED ]]
fi
export PD10_WLAN_NATIVE=1
export PD10_AUDIO_RATE=48000
if [[ "$PD10_AUDIO_NATIVE" == 1 ]]; then
 grep -qx '#define PD10_AUDIO_PROFILE_READY 1' "$p/module/pd10-audio-profile.h"
 PD10_AUDIO_RATE=$(awk '/^#define PD10_AUDIO_RATE /{print $3}' "$p/module/pd10-audio-profile.h")
 [[ "$PD10_AUDIO_RATE" == 44100 || "$PD10_AUDIO_RATE" == 48000 ]]
fi
[[ -f "$p/native/MT6620-SOURCE-REVISION" && -f "$p/native/wlan-src/PD10-PORT-CHANGES.txt" ]]
[[ $(cat "$p/native/MT6620-SOURCE-REVISION") == ebc1b2bf704c79438b277c673d411fc6258be6a6 ]]

usb_speed=${PD10_USB_SPEED:-high}
[[ "$PD10_WLAN_STACK" == 0 || "$PD10_WLAN_STACK" == 1 ]]
[[ "$usb_speed" == full || "$usb_speed" == high ]]
dtsflags=(); [[ "$usb_speed" != high ]] || dtsflags+=(-DPD10_USB_HIGH_SPEED=1)
[[ ${PD10_WDT_ENABLE:-0} == 0 || ${PD10_WDT_ENABLE:-0} == 1 ]]
[[ ${PD10_WDT_ENABLE:-0} == 0 ]] || dtsflags+=(-DPD10_WDT_ENABLE=1)
if [[ ${PD10_WMT_BT_TEST:-0} == 1 && ${PD10_WMT_UART:-0} != 1 ]]; then echo 'BT HCI test requires WMT UART' >&2; exit 2; fi
export PD10_SGX_PROBE=${PD10_SGX_PROBE:-0}
export PD10_VCODEC_PROBE=${PD10_VCODEC_PROBE:-0}
export PD10_SGX_RECOVERY_SLIM=0
if [[ "$image_mode" == recovery && "$PD10_SGX_PROBE" == 1 ]]; then export PD10_SGX_RECOVERY_SLIM=1; fi
for opt in PD10_MSDC_DMA PD10_BMA_ACTIVE PD10_WMT_UART PD10_EMMC_WIDE PD10_WMT_BT_TEST PD10_EMMC_DMA PD10_BT_ENABLE PD10_SGX_PROBE PD10_VCODEC_PROBE; do
 value=${!opt:-0}; [[ "$value" == 0 || "$value" == 1 ]]
 [[ "$value" == 0 ]] || dtsflags+=("-D$opt=1")
done
if [[ "$PD10_WLAN_STACK" == 1 ]]; then
 (cd /opt/pd10-wlan-armhf; sha256sum -c SHA256SUMS-wifi)
 grep -qx 'nl80211,wext' /opt/pd10-wlan-armhf/wpa-backends || { echo 'Native nl80211 required' >&2; exit 1; }
 for binary in wpa_supplicant wpa_cli; do
  arm-linux-gnueabihf-readelf -h "/opt/pd10-wlan-armhf/$binary" | grep -Eq 'Machine:.*ARM'
  if arm-linux-gnueabihf-readelf -l "/opt/pd10-wlan-armhf/$binary" | grep -q INTERP; then echo 'Non-static WPA binary' >&2; exit 1; fi
 done
fi
[[ $(git -C linux rev-parse HEAD) == 9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce ]]
cmp /work/.pd10-v32-baseline.config "$base/kernel.config"
for opt in MMC MMC_BLOCK I2C; do grep -qx "CONFIG_${opt}=y" "$base/kernel.config"; done
grep -qx 'CONFIG_INITRAMFS_SOURCE="/work/rootfs.list"' "$base/kernel.config"
(cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
if [[ -s /work/out-v30.12-unified/SHA256SUMS ]]; then (cd /work/out-v30.12-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.13-unified/SHA256SUMS ]]; then (cd /work/out-v30.13-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.14-unified/SHA256SUMS ]]; then (cd /work/out-v30.14-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.15-unified/SHA256SUMS ]]; then (cd /work/out-v30.15-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.16-unified/SHA256SUMS ]]; then (cd /work/out-v30.16-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.17-unified/SHA256SUMS ]]; then (cd /work/out-v30.17-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.18-unified/SHA256SUMS ]]; then (cd /work/out-v30.18-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.19-unified/SHA256SUMS ]]; then (cd /work/out-v30.19-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.20-unified/SHA256SUMS ]]; then (cd /work/out-v30.20-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.21-unified/SHA256SUMS ]]; then (cd /work/out-v30.21-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.22-unified/SHA256SUMS ]]; then (cd /work/out-v30.22-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.23-unified/SHA256SUMS ]]; then (cd /work/out-v30.23-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.24-unified/SHA256SUMS ]]; then (cd /work/out-v30.24-unified; sha256sum -c SHA256SUMS >/dev/null); fi
# Hotfix: verify and link media before modifying the kernel config/rootfs.
source "$p/cache/common.sh"
pd10_cached_binary "$p/pd10-media" "$PD10_CACHE_KEY|$PD10_AUDIO_NATIVE|$PD10_AUDIO_RATE" "$p/build-media.sh" "$p/media/pd10-media.c" "$p/media/"*.h -- bash "$p/build-media.sh" "$p/media/pd10-media.c" "$p/pd10-media"
pd10_cached_binary "$p/nano-net" "$PD10_CACHE_KEY" "$p/build-nanonet.sh" "$p/nanonet/nano-net.c" "$p/nanonet/"*.h -- bash "$p/build-nanonet.sh" "$p/nano-net"
stage=$(mktemp -d /work/.unified-out-XXXXXXXX)
trap 'rm -rf -- "$stage"' EXIT
# This path is fixed within the container; cached Kbuild command files remain valid.
# The original rootfs.list remains the input to prepare.py and is never modified.
cache_dir=/work/linux/.pd10-v32-build
mkdir -p "$cache_dir"
bootstrap="$cache_dir/stage0.cpio"
[[ -s "$bootstrap" ]] || {
 printf 'dir /dev 0755 0 0\nnod /dev/console 0600 0 0 c 5 1\n' > "$stage/seed.list"
 test -x linux/usr/gen_init_cpio
 linux/usr/gen_init_cpio -t 0 "$stage/seed.list" > "$stage/seed.cpio"
 install -m 0644 "$stage/seed.cpio" "$bootstrap"
 rm -f "$stage/seed.list" "$stage/seed.cpio"
}
# Base MUSB remains unchanged; validate cached source against original or previously applied hash.
musb=linux/drivers/usb/musb/pd10-musb.c
if ! cmp -s "$musb" "$p/storage/pd10-musb.original.c" && ! cmp -s "$musb" "$p/storage/pd10-musb.c"; then
 [[ -s "$cache_dir/musb.sha256" ]] && (cd /work; sha256sum -c "$cache_dir/musb.sha256") || { echo 'Unexpected cached MUSB source' >&2; exit 1; }
fi
pd10_copy_changed "$p/storage/pd10-musb.c" "$musb"
sha256sum "$musb" > "$cache_dir/musb.sha256"
# Compute desired config from the immutable baseline, not the last build.
# Resolve dependencies into a temporary file; do not touch the live .config
# when its effective contents are identical.
desired="$stage/desired.config"
cp "$base/kernel.config" "$desired"
# Existing g_serial is built-in and monopolizes the UDC. Replace it only in
# this image; CONFIGFS built-ins need no modprobe/udev on the target.
linux/scripts/config --file "$desired" --disable USB_G_SERIAL --enable USB_CONFIGFS --enable USB_CONFIGFS_ACM --enable USB_CONFIGFS_MASS_STORAGE
if [[ "$PD10_WLAN_STACK" == 1 ]]; then PD10_CONFIG_FILE="$desired" bash "$p/network/kernel-network.sh" /work/linux; fi
linux/scripts/config --file "$desired" --disable HZ_100 --enable HZ_250
for opt in HIGH_RES_TIMERS RTC_CLASS RTC_INTF_DEV RTC_INTF_SYSFS RTC_INTF_PROC INPUT INPUT_EVDEV IIO POWER_SUPPLY WATCHDOG WATCHDOG_CORE WATCHDOG_HANDLE_BOOT_ENABLED WATCHDOG_SYSFS; do
 linux/scripts/config --file "$desired" --enable "$opt"
done
if [[ ${PD10_WMT_UART:-0} == 1 ]]; then
 for opt in SERIAL_8250 SERIAL_8250_MT6577; do linux/scripts/config --file "$desired" --enable "$opt"; done
fi
if [[ ${PD10_SGX_PROBE:-0} == 1 ]]; then
 # DRM_KMS_HELPER is a non-prompt Kconfig symbol in Linux 5.19; DRM_VKMS=m selects it
 # without packaging vkms.ko or enabling DRM_FBDEV_EMULATION.
 linux/scripts/config --file "$desired" --module DRM --disable DRM_FBDEV_EMULATION --module DRM_VKMS --disable DRM_LEGACY --disable DRM_DEBUG_MM --disable DRM_LOAD_EDID_FIRMWARE --disable DRM_DP_AUX_CHARDEV --disable DRM_DP_CEC --disable DRM_DEBUG_FS
fi
# Linux 5.19 usr/Kconfig explicitly supports compressing the raw built-in
# initramfs together with the kernel, avoiding nested XZ's 1 MiB dictionary.
# The ARM zImage still uses the original XZ decompressor / legacy format.
grep -qx 'CONFIG_KERNEL_XZ=y' "$desired"
linux/scripts/config --file "$desired" --enable INITRAMFS_COMPRESSION_NONE --disable INITRAMFS_COMPRESSION_XZ
# Rootfs lives outside the boot partition. All components required to mount
# it are built-in, not modules on the inaccessible system filesystem.
if [[ "$image_mode" == emmc ]]; then
 for opt in BLK_DEV_LOOP SQUASHFS SQUASHFS_ZLIB EXT4_FS OVERLAY_FS TMPFS TMPFS_XATTR DEVTMPFS BLK_DEV_INITRD; do
  linux/scripts/config --file "$desired" --enable "$opt"
 done
 linux/scripts/config --file "$desired" --set-val BLK_DEV_LOOP_MIN_COUNT 8
fi
linux/scripts/config --file "$desired" --set-str INITRAMFS_SOURCE "$bootstrap"
make -C linux KCONFIG_CONFIG="$desired" olddefconfig
pd10_copy_changed "$desired" linux/.config
rm -f "$desired" "$desired.old"
grep -qx "CONFIG_INITRAMFS_SOURCE=\"$bootstrap\"" linux/.config
if [[ "$image_mode" == emmc ]]; then
 for opt in BLK_DEV_LOOP SQUASHFS SQUASHFS_ZLIB EXT4_FS OVERLAY_FS TMPFS TMPFS_XATTR DEVTMPFS BLK_DEV_INITRD; do
  grep -qx "CONFIG_${opt}=y" linux/.config || { echo "Missing rootfs prerequisite CONFIG_${opt}=y" >&2; exit 1; }
 done
fi
grep -qx 'CONFIG_INITRAMFS_COMPRESSION_NONE=y' linux/.config
grep -qx 'CONFIG_KERNEL_XZ=y' linux/.config
if [[ ${PD10_WMT_UART:-0} == 1 ]]; then
 for opt in SERIAL_8250 SERIAL_8250_MT6577; do grep -qx "CONFIG_${opt}=y" linux/.config; done
fi
if [[ ${PD10_SGX_PROBE:-0} == 1 ]]; then
 grep -qx 'CONFIG_DRM=m' linux/.config || { echo 'Missing CONFIG_DRM=m for SGX Stage-4a' >&2; exit 1; }
 grep -qx 'CONFIG_DRM_KMS_HELPER=m' linux/.config || { echo 'Missing CONFIG_DRM_KMS_HELPER=m for DRM KMS' >&2; exit 1; }
 grep -qx '# CONFIG_DRM_FBDEV_EMULATION is not set' linux/.config || ! grep -qx 'CONFIG_DRM_FBDEV_EMULATION=y' linux/.config
fi
for opt in HIGH_RES_TIMERS HZ_250 RTC_CLASS INPUT INPUT_EVDEV IIO POWER_SUPPLY WATCHDOG WATCHDOG_CORE WATCHDOG_HANDLE_BOOT_ENABLED WATCHDOG_SYSFS; do grep -qx "CONFIG_${opt}=y" linux/.config || { echo "Missing hardware class CONFIG_${opt}=y" >&2; exit 1; }; done
if [[ "$PD10_WLAN_STACK" == 1 ]]; then
 bash "$p/network/kernel-network.sh" --check /work/linux
fi
for opt in USB_CONFIGFS USB_CONFIGFS_ACM USB_CONFIGFS_MASS_STORAGE USB_LIBCOMPOSITE USB_F_ACM USB_F_MASS_STORAGE CONFIGFS_FS; do
 grep -qx "CONFIG_${opt}=y" linux/.config || { echo "Missing CONFIG_${opt}=y" >&2; exit 1; }
done
grep -qx '# CONFIG_USB_G_SERIAL is not set' linux/.config
[[ $(make -s -C linux kernelrelease) == "$(cat "$base/kernelrelease.txt")" ]]
# Reuse the successful build procedure; only retry the full compile with
# size-oriented optimization if both compression-only attempts overflow.
build_target() {
# Reuse last bootstrap for the export-table pass; never swap in the full rootfs.
make -C linux -j"$jobs" vmlinux modules
# Old external objects must not cross a kernel/toolchain cache identity.
if [[ $(cat "$p/cache/external-key" 2>/dev/null || :) != "$PD10_CACHE_KEY" ]]; then
 make -C linux -j"$jobs" M="$p/native/wlan-src" clean
 make -C linux -j"$jobs" M="$p/module" clean
 printf '%s\n' "$PD10_CACHE_KEY" > "$p/cache/external-key"
fi
bash "$p/network/mt6620/build.sh" /work/linux "$p/native/wlan-src"

if [[ "$PD10_AUDIO_NATIVE" == 1 ]]; then
 for opt in SND SND_PCM; do grep -qx "CONFIG_${opt}=y" linux/.config; done
 grep -qx '# CONFIG_MODULE_UNLOAD is not set' linux/.config
fi
pd10_cached_binary "$p/pd10-wmt" "$PD10_CACHE_KEY" "$p/radio/pd10-wmt.c" "$p/radio/stp-runtime.h" -- arm-linux-gnueabihf-gcc -static -Os -Wall -Wextra -Werror -Wno-misleading-indentation "$p/radio/pd10-wmt.c" -o "$p/pd10-wmt"
arm-linux-gnueabihf-readelf -h "$p/pd10-wmt" | grep -Eq 'Machine:.*ARM'
if arm-linux-gnueabihf-readelf -l "$p/pd10-wmt" | grep -q INTERP; then echo 'WMT not static' >&2; exit 1; fi
python3 "$p/prepare.py" /work > "$p/unified-rootfs.list"
# Keep the renderer's fallback clock epoch until the binary actually changes.
pd10_cached_binary "$p/nano-home" "$PD10_CACHE_KEY" "$p/home/"*.c "$p/home/"*.h "$p/g2d/pd10-g2d-v30.h" "$p/module/pd10-sgx-uapi.h" -- arm-linux-gnueabihf-gcc -DNANO_BUILD_EPOCH="$(date +%s)" -Os -s -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-rpath,/lib/pd10-mesa -Wall -Wextra -Werror -Wno-misleading-indentation "$p/home/nano-home.c" -ldl -o "$p/nano-home"
arm-linux-gnueabihf-readelf -h "$p/nano-home" | grep -Eq 'Machine:.*ARM'
# nano-home is linked dynamically so dlopen() of Mesa/libgallium shares libc/TLS cleanly.
python3 "$p/gen-fw.py"
if [[ "$PD10_AUDIO_NATIVE" == 1 ]]; then
 pd10_cached_binary "$p/pd10-audio-control" "$PD10_CACHE_KEY" "$p/native/pd10-audio-control.c" "$p/media/pd10-audio-diagnostics.h" -- arm-linux-gnueabihf-gcc -static -Os -s -std=c11 -Wall -Wextra -Werror "$p/native/pd10-audio-control.c" -o "$p/pd10-audio-control"
 arm-linux-gnueabihf-readelf -h "$p/pd10-audio-control" | grep -Eq 'Machine:.*ARM'
 if arm-linux-gnueabihf-readelf -l "$p/pd10-audio-control" | grep -q INTERP; then echo 'Audio control client not static' >&2; exit 1; fi
fi
if [[ ${PD10_SGX_PROBE:-0} == 1 ]]; then
 pd10_cached_binary "$p/pd10-sgx-test" "$PD10_CACHE_KEY" "$p/gpu/pd10-sgx-test.c" "$p/gpu/sgx-ta.h" "$p/gpu/sgx-faza3-shaders.h" "$p/gpu/pd10-sgx-gles2.c" "$p/gpu/include/EGL/egl.h" "$p/gpu/include/GLES2/gl2.h" "$p/home/texture565.h" "$p/module/pd10-sgx-uapi.h" -- arm-linux-gnueabihf-gcc -static -Os -s -std=c99 -Wall -Wextra -Werror "$p/gpu/pd10-sgx-test.c" -o "$p/pd10-sgx-test"
 arm-linux-gnueabihf-readelf -h "$p/pd10-sgx-test" | grep -Eq 'Machine:.*ARM'
 if arm-linux-gnueabihf-readelf -l "$p/pd10-sgx-test" | grep -q INTERP; then echo 'SGX test not static' >&2; exit 1; fi
fi
if [[ ${PD10_SGX_RECOVERY_SLIM:-0} != 1 && -f "$p/media/pd10-vcodec-ctl.c" ]]; then
 pd10_cached_binary "$p/pd10-vcodec-ctl" "$PD10_CACHE_KEY" "$p/media/pd10-vcodec-ctl.c" "$p/media/pd10-vcodec-mdp.h" "$p/module/pd10-vcodec-uapi.h" -- arm-linux-gnueabihf-gcc -static -Os -s -std=c11 -Wall -Wextra -Werror "$p/media/pd10-vcodec-ctl.c" -o "$p/pd10-vcodec-ctl"
 arm-linux-gnueabihf-readelf -h "$p/pd10-vcodec-ctl" | grep -Eq 'Machine:.*ARM'
 if arm-linux-gnueabihf-readelf -l "$p/pd10-vcodec-ctl" | grep -q INTERP; then echo 'VCODEC ctl not static' >&2; exit 1; fi
fi
if [[ ${PD10_SGX_RECOVERY_SLIM:-0} != 1 && -f "$p/media/pd10-video.c" && -s /opt/pd10-ffmpeg-armhf/lib/libavcodec.a ]]; then
 pd10_cached_binary "$p/pd10-video" "$PD10_CACHE_KEY" "$p/media/pd10-video.c" "$p/media/pd10-vcodec-engine.h" -- arm-linux-gnueabihf-gcc -DPD10_VIDEO_HAVE_FFMPEG -static -Os -s -std=gnu11 -Wall -Wextra -Werror -I/opt/pd10-ffmpeg-armhf/include -I/usr/include/arm-linux-gnueabihf -idirafter /usr/include "$p/media/pd10-video.c" /opt/pd10-ffmpeg-armhf/lib/libavformat.a /opt/pd10-ffmpeg-armhf/lib/libavcodec.a /opt/pd10-ffmpeg-armhf/lib/libswresample.a /opt/pd10-ffmpeg-armhf/lib/libavutil.a /usr/lib/arm-linux-gnueabihf/libmbedtls.a /usr/lib/arm-linux-gnueabihf/libmbedx509.a /usr/lib/arm-linux-gnueabihf/libmbedcrypto.a /usr/lib/arm-linux-gnueabihf/libz.a -lm -pthread -o "$p/pd10-video"
 arm-linux-gnueabihf-readelf -h "$p/pd10-video" | grep -Eq 'Machine:.*ARM'
 if arm-linux-gnueabihf-readelf -l "$p/pd10-video" | grep -q INTERP; then echo 'PD10 video player not static' >&2; exit 1; fi
fi
if [[ ${PD10_MESA_STACK:-0} == 1 && ${PD10_SGX_RECOVERY_SLIM:-0} != 1 && -f "$p/home/pd10-mesa-mini.c" ]]; then
 pd10_cached_binary "$p/pd10-mesa-mini" "$PD10_CACHE_KEY" "$p/home/pd10-mesa-mini.c" "$p/home/mesa-gl.h" -- arm-linux-gnueabihf-gcc -O2 -s -Wall -Wextra -Werror -Wl,-rpath,/lib/pd10-mesa -I"$p/home" "$p/home/pd10-mesa-mini.c" -ldl -o "$p/pd10-mesa-mini"
 arm-linux-gnueabihf-readelf -h "$p/pd10-mesa-mini" | grep -Eq 'Machine:.*ARM'
fi
if [[ ${PD10_MESA_STACK:-0} == 1 && ${PD10_SGX_RECOVERY_SLIM:-0} != 1 && -f /opt/pd10-mesa-armhf/bin/pd10-mesa-smoke ]]; then
 cp -f /opt/pd10-mesa-armhf/bin/pd10-mesa-smoke "$p/pd10-mesa-smoke"
 chmod 0755 "$p/pd10-mesa-smoke"
 arm-linux-gnueabihf-readelf -h "$p/pd10-mesa-smoke" | grep -Eq 'Machine:.*ARM'
fi
python3 "$p/prepare.py" /work > "$p/unified-rootfs.list"
make -C linux -j"$jobs" M="$p/module" modules
audio_build_report="$p/native/audio-arm-build.txt"
{
 printf 'AUDIO_PROFILE_KIND=%s\nAUDIO_NATIVE=%s\nAUDIO_PCM_ROUTE_READY=%s\nAUDIO_HARDWARE_OUTPUT=UNVERIFIED\n' "$audio_profile_kind" "$PD10_AUDIO_NATIVE" "$audio_pcm_ready"
 kernel_release=$(make -s -C linux kernelrelease)
 [[ "$kernel_release" =~ ^5\.19([.-]|$) ]]
 printf 'KERNEL_RELEASE=%s\n' "$kernel_release"
} > "$audio_build_report"
if [[ "$PD10_AUDIO_NATIVE" == 1 ]]; then
 # READY=0 compiles only the stub and cannot satisfy this gate. Inspect the
 # actual ARM ELF built for the kernel, not just a header or host mock.
 arm-linux-gnueabihf-readelf -h "$p/module/pd10-audio-native.ko" | grep -Eq 'Machine:.*ARM'
 audio_symbols=$(arm-linux-gnueabihf-nm -u "$p/module/pd10-audio-native.ko")
 for symbol in snd_devm_card_new snd_card_register snd_ctl_new1 snd_ctl_add; do
  grep -Eq "[[:space:]]U[[:space:]]+$symbol$" <<< "$audio_symbols" || { echo "Missing active ALSA branch: $symbol" >&2; exit 1; }
 done
 printf 'ARM_ACTIVE_CONTROL_BRANCH=PASS\n' >> "$audio_build_report"
 if [[ "$audio_pcm_ready" == 1 ]]; then
  for symbol in snd_pcm_new snd_pcm_set_ops snd_pcm_period_elapsed; do
   grep -Eq "[[:space:]]U[[:space:]]+$symbol$" <<< "$audio_symbols" || { echo "Missing active PCM branch: $symbol" >&2; exit 1; }
  done
  printf 'ARM_ACTIVE_PCM_BRANCH=PASS\nARM_GATE_SCOPE=ALSA_CONTROL_AND_PCM\n' >> "$audio_build_report"
 else
  printf 'ARM_ACTIVE_PCM_BRANCH=NOT_IMPLEMENTED\nARM_GATE_SCOPE=ALSA_CONTROL_AND_TONE_ONLY\n' >> "$audio_build_report"
  echo 'SOURCE_PCM_READY=0: this artifact has no active PCM endpoint; the ARM gate validates compilation of controls and the test path, not normal PCM playback.' >> "$audio_build_report"
 fi
 (cd "$p/module"; sha256sum pd10-audio-native.c pd10-audio-native.ko pd10-audio-profile.h pd10-audio-transport.h) >> "$audio_build_report"
 (cd "$p"; sha256sum native/pd10-audio-control.c pd10-audio-control) >> "$audio_build_report"
 if [[ "$audio_profile_kind" == SOURCE_DERIVED_UNVERIFIED ]]; then
  arm-linux-gnueabihf-readelf -p .modinfo "$p/module/pd10-audio-native.ko" | grep -Fq 'audio_profile=SOURCE_DERIVED_UNVERIFIED'
  (cd "$p/module"; sha256sum pd10-audio-source-profile.h) >> "$audio_build_report"
 else
  (cd "$p/module"; sha256sum pd10-audio-profile-regs.h) >> "$audio_build_report"
 fi
else
 printf 'ARM_ACTIVE_CONTROL_BRANCH=NOT_SELECTED\nARM_ACTIVE_PCM_BRANCH=NOT_SELECTED\nARM_GATE_SCOPE=DIAGNOSTIC_STUB_ONLY\n' >> "$audio_build_report"
fi
python3 - "$p" <<'PY_CHECK'
import sys
from pathlib import Path
p=Path(sys.argv[1]);fw=(p/'stock-firmware/WIFI_RAM_CODE').read_bytes()
assert fw in (p/'module/pd10-mt6620-hif.ko').read_bytes(), 'Original firmware missing from ARM module'
print('PASS: exact recovered firmware embedded in built ARM module')
PY_CHECK
for mod in pd10-mt6575-display pd10-msdc-pio pd10-audio-native clk-mt6575-pd10 pd10-extra-mmc pd10-camera-id pd10-audio-diag pd10-watchdog pd10-auxadc pd10-keypad pd10-gt827 i2c-mt6575-pd10 pd10-aux-i2c pd10-mt6620-hif pd10-sgx-probe pd10-vcodec-drv regulator-mt6329-pd10; do
 test -s "$p/module/$mod.ko"
 arm-linux-gnueabihf-readelf -h "$p/module/$mod.ko" | grep -Eq 'Machine:.*ARM'
done
if [[ ${PD10_SGX_PROBE:-0} == 1 ]]; then
 test -s linux/drivers/gpu/drm/drm.ko
 arm-linux-gnueabihf-readelf -h linux/drivers/gpu/drm/drm.ko | grep -Eq 'Machine:.*ARM'
fi
[[ $(make -s -C linux kernelrelease) == "$(cat "$base/kernelrelease.txt")" ]]
arm-linux-gnueabihf-gcc -E "${dtsflags[@]}" -nostdinc -I linux/arch/arm/boot/dts -I linux/include -I linux/scripts/dtc/include-prefixes -undef -D__DTS__ -x assembler-with-cpp "$p/unified.dts" > "$p/unified.pre.dts"
linux/scripts/dtc/dtc -I dts -O dtb -o "$p/unified.dtb" "$p/unified.pre.dts"
linux/scripts/dtc/dtc -I dtb -O dts -o "$p/unified.compiled.dts" "$p/unified.dtb"
for compat in g2d-v30 msdc0-emmc-lab msdc3-sdio-lab camera-id-lab audio-diag mt6575-auxadc mt6575-keypad; do grep -q "yecon,pd10-$compat" "$p/unified.compiled.dts"; done
if grep -q 'yecon,pd10-sgx-identify-v29' "$p/unified.compiled.dts"; then echo 'SGX prohibited in unified build' >&2; exit 1; fi
grep -q 'pd10.mode=home-g2d' "$p/unified.compiled.dts"
# Check DMA on the actual controller node, not merely the total count.
python3 "$p/emmc/verify-mmc-dt.py" "$p/unified.compiled.dts" "${PD10_EMMC_DMA:-0}" "${PD10_MSDC_DMA:-0}" "${PD10_EMMC_WIDE:-0}"
count=$(grep -c 'yecon,bma-active;' "$p/unified.compiled.dts" || :)
[[ "$count" == "$(( ${PD10_BMA_ACTIVE:-0} * 2 ))" ]]
count=$(grep -c 'yecon,emmc-wide;' "$p/unified.compiled.dts" || :)
[[ "$count" == "${PD10_EMMC_WIDE:-0}" ]]
count=$(grep -c 'yecon,wmt-bt-test;' "$p/unified.compiled.dts" || :)
[[ "$count" == "${PD10_WMT_BT_TEST:-0}" ]]
for property in wmt-uart wmt-before-sdio wmt-uart-clock; do
 count=$(grep -c "yecon,$property;" "$p/unified.compiled.dts" || :)
 [[ "$count" == "${PD10_WMT_UART:-0}" ]]
done
count=$(grep -c 'yecon,pd10-sgx-probe' "$p/unified.compiled.dts" || :)
[[ "$count" == "${PD10_SGX_PROBE:-0}" ]]
count=$(grep -c 'yecon,pd10-vcodec-probe' "$p/unified.compiled.dts" || :)
[[ "$count" == "${PD10_VCODEC_PROBE:-0}" ]]
python3 "$p/verify-usb-dt.py" "$p/unified.compiled.dts" "$usb_speed"
# Build the full runtime once, using precisely the previous manifest and
# Linux's own newc generator. Keep it outside the boot image.
test -x linux/usr/gen_init_cpio
stripped_ko_dir=''
if [[ "${PD10_SGX_RECOVERY_SLIM:-0}" == 1 ]]; then
 stripped_ko_dir="$stage/stripped-ko"
 rm -rf "$stripped_ko_dir"; mkdir -p "$stripped_ko_dir"
 cpio_list="$stage/recovery-rootfs.list"
 : > "$cpio_list"
 while IFS= read -r line; do
  if [[ "$line" == file\ /lib/pd10/*.ko\ * ]]; then
   read -r _ dst src mode uid gid <<< "$line"
   base_ko=${src##*/}
   cp "$src" "$stripped_ko_dir/$base_ko"
   arm-linux-gnueabihf-strip --strip-unneeded "$stripped_ko_dir/$base_ko"
   printf 'file %s %s %s %s %s\n' "$dst" "$stripped_ko_dir/$base_ko" "$mode" "$uid" "$gid" >> "$cpio_list"
  else
   printf '%s\n' "$line" >> "$cpio_list"
  fi
 done < "$p/unified-rootfs.list"
 linux/usr/gen_init_cpio -t 0 "$cpio_list" > "$stage/system-rootfs.cpio"
else
 linux/usr/gen_init_cpio -t 0 "$p/unified-rootfs.list" > "$stage/system-rootfs.cpio"
fi
python3 "$p/cache/normalize-cpio.py" "$stage/system-rootfs.cpio"
PD10_STRIPPED_KO_DIR="$stripped_ko_dir" python3 "$p/verify.py" /work "$stage/system-rootfs.cpio"
python3 "$p/cache/preflight.py" --archive "$stage/system-rootfs.cpio"
if [[ "$image_mode" == recovery ]]; then
 # Embed the complete verified runtime and retain the original PID1, not the eMMC stage0.
 # No state authorization is passed to the eMMC module by this init.
 pd10_copy_changed "$stage/system-rootfs.cpio" "$bootstrap"
 make_zimage "$compression"
 cmp "$bootstrap" linux/usr/initramfs_inc_data
else
pd10_cached_binary "$p/emmc/pd10-stage" "$PD10_CACHE_KEY" "$p/emmc/stage.c" "$p/emmc/layout.h" "$p/module/pd10-emmc-state.h" "$p/module/pd10-emmc-layout.h" -- arm-linux-gnueabihf-gcc -static -Os -s -Wall -Wextra -Werror "$p/emmc/stage.c" -o "$p/emmc/pd10-stage"
arm-linux-gnueabihf-readelf -h "$p/emmc/pd10-stage" | grep -Eq 'Machine:.*ARM'
if arm-linux-gnueabihf-readelf -l "$p/emmc/pd10-stage" | grep -q INTERP; then echo 'Non-static stage0' >&2; exit 1; fi
python3 "$p/emmc/make-stage0.py" "$p" "$stage/system-rootfs.cpio"
cp "$p/emmc/system-id.txt" "$stage/system-id.txt"
linux/usr/gen_init_cpio -t 0 "$p/emmc/stage0.list" > "$stage/stage0.cpio"
python3 "$p/cache/normalize-cpio.py" "$stage/stage0.cpio"
pd10_copy_changed "$stage/stage0.cpio" "$bootstrap"
rm -f "$stage/stage0.cpio"
make_zimage "$compression"
python3 "$p/emmc/verify-stage0.py" "$p" linux/usr/initramfs_inc_data
fi
cp linux/arch/arm/boot/zImage "$stage/zImage"
cp "$p/unified.dtb" "$p/unified.compiled.dts" "$stage/"
python3 "$p/image/verify-zimage.py" /work/linux "$bootstrap"
}
source "$p/image/recovery.sh"
report="$p/image-size-report.txt"
printf 'RUNTIME_REVISION=%s\nIMAGE_MODE=%s\nAUDIO_NATIVE=%s\n' "$runtime_revision" "$image_mode" "$PD10_AUDIO_NATIVE" > "$report"
printf 'AUDIO_PROFILE_KIND=%s\nAUDIO_PCM_ROUTE_READY=%s\nAUDIO_HARDWARE_OUTPUT=UNVERIFIED\n' "$audio_profile_kind" "$audio_pcm_ready" >> "$report"
printf 'NANO_NET_ELF_BYTES=%s\nNANO_NET_XZ_ESTIMATE=%s\nCA_BUNDLE_BYTES=%s\n' "$(stat -c %s "$p/nano-net")" "$(xz -1c "$p/nano-net" | wc -c)" "$(stat -c %s /etc/ssl/certs/ca-certificates.crt)" | tee -a "$report"
output="$stage/boot-pd10-nano-v32.6-EXPERIMENTAL.img"
if [[ "$image_mode" == recovery ]]; then output="$stage/recovery-pd10-nano-v32.6-home-EXPERIMENTAL.img"; fi
# Kbuild tracks commands, but not the XZ environment hidden in xz_wrap.sh.
# Invalidate only the compressed payload when the selected compressor changes.
make_zimage() {
 local requested=$1 old
 old=$(cat "$cache_dir/compression" 2>/dev/null || :)
 if [[ "$old" != "$requested" ]]; then rm -f linux/arch/arm/boot/compressed/piggy_data; fi
 if [[ "$requested" == compact ]]; then
  make -C linux -j"$jobs" XZ="$p/image/xz-compact.sh" zImage
 else
  make -C linux -j"$jobs" zImage
 fi
 printf '%s\n' "$requested" > "$cache_dir/compression"
}
try_pack() {
 if [[ "$image_mode" == recovery ]]; then
  pd10_pack_recovery /work/pack-v22.py /work/base-v05.img "$stage/zImage" "$stage/unified.dtb" "$output" "$report" "$1"
 else
  pd10_pack_recovery "$p/emmc/pack-normal.py" /work/base-v05.img "$stage/zImage" "$stage/unified.dtb" "$output" "$report" "$1"
 fi
}
# Retain a previously selected -Os build across versions rather than toggling
# flags (which would invalidate practically every compiled object).
base_kcflags=${KCFLAGS-}
optimization=$(cat "$cache_dir/preferred-optimization" 2>/dev/null || echo original)
compression=$(cat "$cache_dir/preferred-compression" 2>/dev/null || echo default)
[[ "$optimization" == original || "$optimization" == size ]]
[[ "$compression" == default || "$compression" == compact ]]
if [[ "$optimization" == size ]]; then export KCFLAGS="${base_kcflags:+$base_kcflags }-Os"; fi
build_target
if try_pack "$optimization-$compression"; then :; else
 rc=$?; [[ $rc == 42 ]] || exit "$rc"
 # Try only the other compression mode, then a size-optimized kernel if needed.
 if [[ "$compression" == default ]]; then compression=compact; else compression=default; fi
 make_zimage "$compression"
 python3 "$p/image/verify-zimage.py" /work/linux "$bootstrap"
 cp linux/arch/arm/boot/zImage "$stage/zImage"
 if try_pack "$optimization-$compression"; then :; else
  rc=$?; [[ $rc == 42 ]] || exit "$rc"
  if [[ "$optimization" == size ]] || grep -qx 'CONFIG_CC_OPTIMIZE_FOR_SIZE=y' linux/.config; then
   echo 'Image still oversized with size-optimized kernel. No image published.' >&2; exit 1
  fi
  echo 'PD10: compression alone insufficient. One automatic -Os build, same features and module checks.'
  LC_ALL=C sort linux/Module.symvers > "$stage/first.Module.symvers"
  export KCFLAGS="${base_kcflags:+$base_kcflags }-Os"
  optimization=size
  printf '%s\n' "$optimization" > "$cache_dir/preferred-optimization"
  build_target
  LC_ALL=C sort linux/Module.symvers > "$stage/size.Module.symvers"
  cmp "$stage/first.Module.symvers" "$stage/size.Module.symvers" || { echo 'Kernel export table changed with -Os; refusing mixed ABI' >&2; exit 1; }
  rm -f "$stage/first.Module.symvers" "$stage/size.Module.symvers"
  if try_pack "$optimization-$compression"; then :; else
   rc=$?; [[ $rc == 42 ]] || exit "$rc"
   if [[ "$compression" == default ]]; then compression=compact; else compression=default; fi
   make_zimage "$compression"
   python3 "$p/image/verify-zimage.py" /work/linux "$bootstrap"
   cp linux/arch/arm/boot/zImage "$stage/zImage"
   if try_pack "$optimization-$compression"; then :; else
    rc=$?; [[ $rc == 42 ]] || exit "$rc"
    echo "Selected image still exceeds 6 MiB. No image published. Sizes: $report" >&2; exit 1
   fi
  fi
 fi
fi
printf '%s\n' "$optimization" > "$cache_dir/preferred-optimization"
printf '%s\n' "$compression" > "$cache_dir/preferred-compression"
cp "$report" "$stage/image-size-report.txt"
if [[ "$image_mode" == recovery ]]; then
 # Full runtime and kernel payload are already verified. Publish only one .img.
 mkdir "$stage/recovery-release"
 mv "$output" "$stage/recovery-release/"
 cp "$report" "$stage/recovery-release/image-size-report.txt"
 cp "$audio_build_report" "$stage/recovery-release/"
 cp linux/.config "$stage/recovery-release/kernel.config"
 cp "$p/image/INSTALL-RECOVERY-PL.txt" "$stage/recovery-release/INSTALL-PL.txt"
 mkdir "$stage/recovery-release/ota"
 if [[ -n "$stripped_ko_dir" && -f "$stripped_ko_dir/pd10-sgx-probe.ko" ]]; then
  cp "$stripped_ko_dir/pd10-sgx-probe.ko" "$stage/recovery-release/ota/pd10-sgx-probe.ko"
 elif [[ -f "$p/module/pd10-sgx-probe.ko" ]]; then
  cp "$p/module/pd10-sgx-probe.ko" "$stage/recovery-release/ota/pd10-sgx-probe.ko"
 fi
 [[ ! -f "$p/pd10-sgx-test" ]] || cp "$p/pd10-sgx-test" "$stage/recovery-release/ota/pd10-sgx-test"
 cp "$p/nano-home" "$stage/recovery-release/ota/nano-home"
 cp "$p/nano-net" "$stage/recovery-release/ota/nano-net"
 make -s -C linux kernelrelease > "$stage/recovery-release/ota/kernelrelease.txt"
 printf '%s\n' "$runtime_revision" > "$stage/recovery-release/ota/runtime-version.txt"
 (cd "$stage/recovery-release"; sha256sum *.img image-size-report.txt audio-arm-build.txt kernel.config INSTALL-PL.txt > SHA256SUMS; sha256sum -c SHA256SUMS)
 dest=/work/out-v32.6-recovery
 cmp /work/.pd10-v32-baseline.config "$base/kernel.config"
 (cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
 previous=''
 if [[ -e "$dest" ]]; then previous="$(mktemp -d /work/.recovery-previous-XXXXXXXX)/out-v32.6-recovery"; mv "$dest" "$previous"; fi
 if ! mv "$stage/recovery-release" "$dest"; then
  [[ -z "$previous" ]] || mv "$previous" "$dest"
  exit 1
 fi
 echo "PASS: $dest; one Recovery image, no SYSTEM; baseline unchanged. Hardware unverified."
 exit 0
fi
cp "$p/emmc/INSTALL-PL.txt" "$stage/"
cp "$p/CHANGES-v32.0.txt" "$p/CHANGES-v32.1.txt" "$p/CHANGES-v32.2.txt" "$p/CHANGES-v32.3.txt" "$p/CHANGES-v32.6.txt" "$stage/"
cp "$p/README-PL.txt" "$p/STOCK-EVIDENCE.txt" "$p/PD10-USB-capture.sh" "$p/Prepare-PD10-photos.py" "$p/"Capture-PD10-Stock-*.sh "$stage/"
cp "$p/module/"*.ko "$stage/"
cp "$p/nano-home" "$p/pd10-media" "$p/pd10-wmt" "$p/nano-net" "$stage/"
if [[ "$PD10_WLAN_STACK" == 1 ]]; then
 mkdir "$stage/network"
 cp /opt/pd10-wlan-armhf/{wpa_supplicant,wpa_cli,wpa-backends,wpa-build.config,regulatory.db,regulatory.db.p7s,SHA256SUMS-wifi} "$stage/network/"
 cp "$p/network/"{wifi-service.sh,dhcp-event.sh} "$stage/network/"
fi
cp "$p/CHANGES-v30.22.txt" "$p/CHANGES-v30.23.txt" "$p/CHANGES-v31.2.3.txt" "$p/CHANGES-v31.2.4.txt" "$p/CHANGES-v31.2.5.txt" "$p/CHANGES-v31.2.6.txt" "$p/CHANGES-v31.2.7.txt" "$p/PD10-PORT-STATUS.txt" "$stage/"
cp "$p/native/MT6620-SOURCE-REVISION" "$p/native/wlan-src/PD10-PORT-CHANGES.txt" "$p/native/wlan-src/pd10-symbols.txt" "$stage/"
if [[ "$PD10_WLAN_NATIVE" == 1 ]]; then cp "$p/native/wlan_mt6620.ko" "$stage/"; fi
cp "$audio_build_report" "$stage/"
if [[ "$PD10_AUDIO_NATIVE" == 1 ]]; then
 cp "$p/pd10-audio-control" "$stage/"
 cp "$p/module/"pd10-audio-profile*.h "$stage/"
 if [[ "$audio_profile_kind" == SOURCE_DERIVED_UNVERIFIED ]]; then cp "$p/module/pd10-audio-source-profile.h" "$stage/"; fi
fi
# Preserve original extracted firmware alongside the module containing WIFI_RAM_CODE.
# No legacy kernel modules are loaded.
(cd "$p/stock-firmware"; sha256sum -c SHA256SUMS)
mkdir "$stage/firmware-mt6620"
cp "$p/stock-firmware/"* "$stage/firmware-mt6620/"
cp linux/.config "$stage/kernel.config"
# Do not restore or rebuild v30.11: its kernel tree is not mounted here.
cmp /work/.pd10-v32-baseline.config "$base/kernel.config"
(cd "$base"; sha256sum -c SHA256SUMS >/dev/null)
if [[ -s /work/out-v30.12-unified/SHA256SUMS ]]; then (cd /work/out-v30.12-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.13-unified/SHA256SUMS ]]; then (cd /work/out-v30.13-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.14-unified/SHA256SUMS ]]; then (cd /work/out-v30.14-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.15-unified/SHA256SUMS ]]; then (cd /work/out-v30.15-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.16-unified/SHA256SUMS ]]; then (cd /work/out-v30.16-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.17-unified/SHA256SUMS ]]; then (cd /work/out-v30.17-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.18-unified/SHA256SUMS ]]; then (cd /work/out-v30.18-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.19-unified/SHA256SUMS ]]; then (cd /work/out-v30.19-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.20-unified/SHA256SUMS ]]; then (cd /work/out-v30.20-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.21-unified/SHA256SUMS ]]; then (cd /work/out-v30.21-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.22-unified/SHA256SUMS ]]; then (cd /work/out-v30.22-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.23-unified/SHA256SUMS ]]; then (cd /work/out-v30.23-unified; sha256sum -c SHA256SUMS >/dev/null); fi
if [[ -s /work/out-v30.24-unified/SHA256SUMS ]]; then (cd /work/out-v30.24-unified; sha256sum -c SHA256SUMS >/dev/null); fi
{
 echo 'PD10 v32.6-r3; source candidate, not hardware-certified'
 echo 'ARM modules compiled; full runtime and minimal embedded initramfs verified.'
 echo "BOOTIMG compression: raw bootstrap initramfs + outer ARM XZ; optimization=$optimization"
 echo 'Candidate prepared. Host packaging assembles SYSTEM SquashFS and journaled ext4 state; its SHA256SUMS and report certify that separate step.'
 echo 'eMMC geometry is read from EXT_CSD at boot; MBR/EBR/SYSTEM are validated before use. State writes require matching identity and readback.'
 printf 'WMT UART=%s; eMMC SDR 4/8 bit=%s; continuous BT HCI=%s; legacy one-shot BT=%s\n' "${PD10_WMT_UART:-0}" "${PD10_EMMC_WIDE:-0}" "${PD10_BT_ENABLE:-0}" "${PD10_WMT_BT_TEST:-0}"
 printf 'SDIO basic DMA=%s; eMMC basic DMA=%s; BMA250 active sampling=%s\n' "${PD10_MSDC_DMA:-0}" "${PD10_EMMC_DMA:-0}" "${PD10_BMA_ACTIVE:-0}"
 printf 'USB speed=%s; native audio=%s (%s Hz); WLAN stack=%s; built native driver=%s\n' "$usb_speed" "$PD10_AUDIO_NATIVE" "$PD10_AUDIO_RATE" "$PD10_WLAN_STACK" "$PD10_WLAN_NATIVE"
 printf 'AUDIO_PROFILE_KIND=%s\nAUDIO_PCM_ROUTE_READY=%s\nAUDIO_HARDWARE_OUTPUT=UNVERIFIED\n' "$audio_profile_kind" "$audio_pcm_ready"
 echo 'Native MT6620 STA is built against this kernel. Continuous WMT/STP and optional HCI transport require hardware verification; no Wi-Fi association or Bluetooth pairing is claimed.'
 echo 'G2D is 2D only. SGX531 kernel/userspace 3D port remains incomplete.'
 if [[ "$audio_profile_kind" == SOURCE_DERIVED_UNVERIFIED ]]; then
  echo 'Source-derived analog sequence and explicit speaker test compiled into native ALSA driver; no live capture used. Audible output remains unverified.'
  if [[ "$audio_pcm_ready" == 1 ]]; then echo 'Source-derived DL1 PCM route compiled and enabled as an unverified hardware candidate; ARM compilation does not confirm audible playback.'; fi
  if [[ "$audio_pcm_ready" == 0 ]]; then echo 'Normal DL1 PCM route is not implemented by this source profile; music/alarm playback is not enabled by the internal test generator.'; fi
 elif [[ "$PD10_AUDIO_NATIVE" == 1 ]]; then
  echo 'Native audio profile reused or validated from active stock PCM; hardware output unverified.'
 else
  echo 'Native PCM playback unavailable: no verified active stock profile; diagnostic audio driver only.'
 fi
 arm-linux-gnueabihf-gcc --version | head -n1
} > "$stage/build-report.txt"
mkdir -p "$stage/ota-extra"
for bin_extra in pd10-sgx-test pd10-vcodec-ctl pd10-mesa-smoke pd10-mesa-mini; do
 [[ ! -f "$p/$bin_extra" ]] || cp -f "$p/$bin_extra" "$stage/ota-extra/$bin_extra"
done
if [[ ${PD10_MESA_STACK:-0} == 1 && -d /opt/pd10-mesa-armhf/lib ]]; then
 for mesa_so in libdrm.so.2 libglapi.so.0 libgbm.so.1 libEGL.so.1 libGLESv2.so.2 sgx_dri.so libpd10_sgx_winsys.so; do
  [[ ! -f "/opt/pd10-mesa-armhf/lib/$mesa_so" ]] || cp -Lf "/opt/pd10-mesa-armhf/lib/$mesa_so" "$stage/ota-extra/$mesa_so"
 done
 [[ ! -f /opt/pd10-mesa-armhf/mesa-build-info.txt ]] || cp -f /opt/pd10-mesa-armhf/mesa-build-info.txt "$stage/mesa-build-info.txt"
fi
(cd "$stage"; sha256sum *.img *.dtb *.dts *.ko zImage kernel.config README-PL.txt STOCK-EVIDENCE.txt *.sh Prepare-PD10-photos.py nano-home pd10-media pd10-wmt nano-net build-report.txt audio-arm-build.txt CHANGES-v30.22.txt CHANGES-v30.23.txt CHANGES-v31.2.3.txt CHANGES-v31.2.4.txt CHANGES-v31.2.5.txt CHANGES-v31.2.6.txt CHANGES-v31.2.7.txt CHANGES-v32.0.txt CHANGES-v32.1.txt CHANGES-v32.2.txt CHANGES-v32.3.txt CHANGES-v32.6.txt INSTALL-PL.txt system-rootfs.cpio system-id.txt image-size-report.txt PD10-PORT-STATUS.txt MT6620-SOURCE-REVISION PD10-PORT-CHANGES.txt pd10-symbols.txt firmware-mt6620/* > SHA256SUMS; if [[ -d network ]]; then sha256sum network/* >> SHA256SUMS; fi; if [[ -d ota-extra ]] && compgen -G "ota-extra/*" >/dev/null; then sha256sum ota-extra/* >> SHA256SUMS; fi; if [[ -f mesa-build-info.txt ]]; then sha256sum mesa-build-info.txt >> SHA256SUMS; fi; if [[ -f pd10-audio-profile.h ]]; then sha256sum pd10-audio-profile*.h >> SHA256SUMS; fi; if [[ -f pd10-audio-source-profile.h ]]; then sha256sum pd10-audio-source-profile.h >> SHA256SUMS; fi; if [[ -f pd10-audio-control ]]; then sha256sum pd10-audio-control >> SHA256SUMS; fi; sha256sum -c SHA256SUMS)
dest=/work/out-v32.6-candidate
if [[ -e "$dest" ]]; then mv "$dest" "$(mktemp -d /work/.unified-previous-XXXXXXXX)/out-v32.6-candidate"; fi
mv "$stage" "$dest"
echo "PASS: $dest; original out-v30.11 verified unchanged; v32 kernel cache retained"
