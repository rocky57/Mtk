#!/usr/bin/env bash
# Run inside the existing Debian Bookworm ARM cross-toolchain container.
# Source comes from authenticated Debian repositories, not random binaries.
set -Eeuo pipefail
[[ $# == 1 ]] || { echo 'Usage: build-wifi.sh OUTPUT_DIRECTORY' >&2; exit 2; }
out=$(mkdir -p "$1" && cd "$1" && pwd -P)
tools=$(cd -- "$(dirname -- "$0")" && pwd -P)
# Docker keeps these two source files together in a small test-only directory.
[[ -f "$tools/test-wpa-config.py" ]] || tools=/tmp/pd10-wifi-tests
[[ -f "$tools/test-wpa-config.py" && -f "$tools/wifi-service.sh" ]] || { echo 'Missing WPA runtime/parser test sources' >&2; exit 1; }
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
apt-get source wpa
mapfile -t roots < <(find "$tmp" -maxdepth 2 -type d -name wpa_supplicant)
[[ ${#roots[@]} == 1 ]] || { echo 'Unexpected Debian wpa source layout' >&2; exit 1; }
cd "${roots[0]}"
cat > .config <<'CONF'
CONFIG_DRIVER_WEXT=y
CONFIG_CTRL_IFACE=y
CONFIG_BACKEND=file
CONFIG_TLS=internal
CONFIG_CRYPTO=internal
CONFIG_INTERNAL_LIBTOMMATH=y
CONFIG_NO_EAP=y
CONFIG_NO_CONFIG_WRITE=y
CONF
# The native MT6620 port exposes cfg80211 only. A WEXT-only build cannot
# control it; fail while building instead of publishing an unusable image.
lib=/usr/lib/arm-linux-gnueabihf
[[ -s "$lib/libnl-3.a" && -s "$lib/libnl-genl-3.a" && -d /usr/include/libnl3 ]] || { echo 'Native MT6620 requires ARM libnl-3/libnl-genl static libraries for nl80211' >&2; exit 1; }
printf 'CONFIG_DRIVER_NL80211=y\nCONFIG_LIBNL32=y\nCFLAGS += -I/usr/include/libnl3\n' >> .config
cat >> .config <<'CONF'
CFLAGS += -Os -ffunction-sections -fdata-sections
LDFLAGS += -static -Wl,--gc-sections
CONF
# Compile the real parser with the same options before publishing the ARM
# binaries. A custom host main calls wpa_config_read; no radio/socket is used.
python3 "$tools/test-wpa-config.py" --source "$PWD" --jobs "${JOBS:-4}"
make -j"${JOBS:-4}" CC=arm-linux-gnueabihf-gcc wpa_supplicant wpa_cli
for f in wpa_supplicant wpa_cli; do
 arm-linux-gnueabihf-strip "$f"
 arm-linux-gnueabihf-readelf -h "$f" | grep -Eq 'Machine:.*ARM'
 if arm-linux-gnueabihf-readelf -l "$f" | grep -q INTERP; then echo "$f is not static" >&2; exit 1; fi
 if arm-linux-gnueabihf-readelf -d "$f" | grep -q NEEDED; then echo "$f requires shared libraries" >&2; exit 1; fi
 install -m755 "$f" "$out/$f"
done
cp .config "$out/wpa-build.config"
if grep -qx 'CONFIG_DRIVER_NL80211=y' .config; then printf 'nl80211,wext\n'; else printf 'wext\n'; fi > "$out/wpa-backends"
(cd "$out"; sha256sum wpa_supplicant wpa_cli wpa-build.config wpa-backends > SHA256SUMS-wifi)
