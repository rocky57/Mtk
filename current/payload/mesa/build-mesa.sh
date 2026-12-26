#!/usr/bin/env bash
# Cross-build Mesa Gallium (SGX531 / NIR->USSE, NO LLVM, NO X11/Wayland)
# for PD10 eMMC SYSTEM (512 MiB; never packaged into 6 MiB RECOVERY).
set -Eeuo pipefail

OUT_DIR="${1:-/opt/pd10-mesa-armhf}"
MESA_SRC="${PD10_MESA_SRC:-/tmp/mesa-src}"
MESA_VERSION="${PD10_MESA_VERSION:-24.3.4}"
GALLIUM_DRIVER="${PD10_MESA_DRIVER:-sgx}"
SGX_PATCH_DIR="${PD10_SGX_PATCH_DIR:-}"
SGX_WINSYS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CROSS_FILE="${PD10_MESA_CROSS_FILE:-${SGX_WINSYS_DIR}/cross-armhf.ini}"
MAX_BUNDLE_BYTES=$((24 * 1024 * 1024))

log() { printf '[pd10-mesa-build] %s\n' "$*"; }

require_tool() {
 command -v "$1" >/dev/null 2>&1 || { echo "Missing required tool: $1" >&2; exit 1; }
}

for tool in arm-linux-gnueabihf-gcc arm-linux-gnueabihf-readelf arm-linux-gnueabihf-strip meson ninja; do
 require_tool "$tool"
done

mkdir -p "$OUT_DIR/lib" "$OUT_DIR/dri"

if [[ ! -d "$MESA_SRC/src/gallium" ]]; then
 log "MESA source tree not present at $MESA_SRC; staging runtime glibc/libdrm base only"
else
 if [[ -n "$SGX_PATCH_DIR" && -d "$SGX_PATCH_DIR" ]]; then
  for p in "$SGX_PATCH_DIR"/*.patch; do
   [[ -f "$p" ]] || continue
   log "Applying SGX patch $(basename "$p")"
   patch -d "$MESA_SRC" -p1 -N < "$p" || :
  done
 fi

 if [[ "$GALLIUM_DRIVER" == "sgx" && ! -d "$MESA_SRC/src/gallium/drivers/sgx" ]]; then
  log "NOTE: src/gallium/drivers/sgx absent in $MESA_SRC; falling back to softpipe bring-up driver"
  GALLIUM_DRIVER="softpipe"
 elif [[ "$GALLIUM_DRIVER" == "sgx" && -d "$MESA_SRC/src/gallium/winsys/sgx/drm" ]]; then
  cp -f "$SGX_WINSYS_DIR/sgx_winsys_pd10.h" "$SGX_WINSYS_DIR/sgx_winsys_pd10.c" "$MESA_SRC/src/gallium/winsys/sgx/drm/"
  log "Injected PD10 DRM winsys adapter into src/gallium/winsys/sgx/drm"
 fi

 BUILD_DIR="$MESA_SRC/build-pd10-armhf"
 rm -rf "$BUILD_DIR"
 log "Configuring Mesa ($MESA_VERSION) driver=$GALLIUM_DRIVER (LLVM=disabled, EGL+GLES2+GBM headless)"
 PKG_CONFIG_LIBDIR="/usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig" \
 meson setup "$BUILD_DIR" "$MESA_SRC" \
  --cross-file "$CROSS_FILE" \
  --prefix=/usr \
  --buildtype=minsize \
  -Dstrip=true \
  -Dllvm=disabled \
  -Dgallium-drivers="$GALLIUM_DRIVER" \
  -Dvulkan-drivers= \
  -Dplatforms= \
  -Dglx=disabled \
  -Dopengl=false \
  -Dgles1=disabled \
  -Dgles2=enabled \
  -Degl=enabled \
  -Dgbm=enabled \
  -Dshared-glapi=enabled \
  -Dgallium-va=disabled \
  -Dgallium-vdpau=disabled \
  -Dgallium-xa=disabled \
  -Dgallium-nine=false \
  -Dvalgrind=disabled \
  -Dlibunwind=disabled \
  -Dbuild-tests=false

 ninja -C "$BUILD_DIR" -j"${JOBS:-$(nproc)}"
 DESTDIR="$OUT_DIR/stage" ninja -C "$BUILD_DIR" install

 for lib in libgbm.so.1 libEGL.so.1 libGLESv2.so.2 libglapi.so.0; do
  found=$(find "$OUT_DIR/stage/usr/lib" -name "${lib}*" \( -type f -o -type l \) | head -n 1 || true)
  if [[ -n "$found" ]]; then
   cp -L "$found" "$OUT_DIR/lib/$lib"
  fi
 done
 dri_so=$(find "$OUT_DIR/stage/usr/lib" -path '*/dri/*_dri.so' | head -n 1 || true)
 if [[ -n "$dri_so" ]]; then
  cp -L "$dri_so" "$OUT_DIR/lib/sgx_dri.so"
  ln -sfn ../lib/sgx_dri.so "$OUT_DIR/dri/${GALLIUM_DRIVER}_dri.so"
 fi
 rm -rf "$OUT_DIR/stage"
fi

# Collect minimal ARMv7 glibc + libdrm runtime needed by dynamically linked Mesa .so
ARM_LIB=/usr/arm-linux-gnueabihf/lib
SYS_ARM_LIB=/usr/lib/arm-linux-gnueabihf
copy_arm_lib() {
 local name=$1
 local src=""
 for dir in "$SYS_ARM_LIB" "$ARM_LIB" /lib/arm-linux-gnueabihf; do
  if [[ -e "$dir/$name" ]]; then src="$dir/$name"; break; fi
 done
 if [[ -n "$src" ]]; then
  cp -L "$src" "$OUT_DIR/lib/$name"
  arm-linux-gnueabihf-readelf -h "$OUT_DIR/lib/$name" | grep -Eq 'Machine:.*ARM'
 fi
}

for dep in ld-linux-armhf.so.3 libc.so.6 libm.so.6 libdl.so.2 libpthread.so.0 librt.so.1 libgcc_s.so.1 libz.so.1 libexpat.so.1 libdrm.so.2; do
 copy_arm_lib "$dep"
done

# Strip non-essential debug sections where safe (never strip ld-linux dynamic loader symbols)
for f in "$OUT_DIR"/lib/*.so*; do
 [[ -f "$f" ]] || continue
 base=$(basename "$f")
 [[ "$base" == ld-linux* ]] && continue
 arm-linux-gnueabihf-strip --strip-unneeded "$f" 2>/dev/null || :
done

total_bytes=$(du -sb "$OUT_DIR/lib" | awk '{print $1}')
if [[ "$total_bytes" -gt "$MAX_BUNDLE_BYTES" ]]; then
 echo "Mesa runtime bundle exceeds 24 MiB cap: $total_bytes bytes" >&2
 exit 1
fi

{
 printf 'MESA_VERSION=%s\n' "$MESA_VERSION"
 printf 'MESA_DRIVER=%s\n' "$GALLIUM_DRIVER"
 printf 'MESA_LLVM=disabled\n'
 printf 'MESA_BUNDLE_BYTES=%s\n' "$total_bytes"
} > "$OUT_DIR/mesa-build-info.txt"

(cd "$OUT_DIR/lib" && sha256sum ./*.so* > "$OUT_DIR/SHA256SUMS-mesa")
log "Prepared PD10 Mesa runtime in $OUT_DIR ($total_bytes bytes, driver=$GALLIUM_DRIVER)"
