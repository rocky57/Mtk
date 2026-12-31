#!/usr/bin/env bash
# Build minimal static ARMv7 NEON FFmpeg libraries (H.264, AAC, MP3, MJPEG, MP4, HLS, HTTP/HTTPS)
# from Debian Bookworm's authenticated source package (same trust model as build-mpg123-static.sh).
set -Eeuo pipefail
export LC_ALL=C DEBIAN_FRONTEND=noninteractive
prefix=${1:-/opt/pd10-ffmpeg-armhf}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

cd "$work"
apt-get source --download-only ffmpeg
shopt -s nullglob
dscs=(ffmpeg_*.dsc)
[[ ${#dscs[@]} == 1 ]]
dpkg-source -x "${dscs[0]}" source
cd source

export PKG_CONFIG_LIBDIR=/usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig
./configure \
 --prefix="$prefix" \
 --enable-cross-compile \
 --cross-prefix=arm-linux-gnueabihf- \
 --target-os=linux \
 --arch=arm \
 --cpu=cortex-a9 \
 --enable-neon \
 --enable-vfp \
 --extra-cflags='-Os -march=armv7-a -mfpu=neon -mfloat-abi=hard -I/usr/include/arm-linux-gnueabihf -idirafter /usr/include' \
 --extra-ldflags='-L/usr/lib/arm-linux-gnueabihf' \
 --extra-libs='-lmbedtls -lmbedx509 -lmbedcrypto -lz -lm -pthread' \
 --pkg-config=pkg-config \
 --enable-static \
 --disable-shared \
 --disable-programs \
 --disable-doc \
 --disable-debug \
 --disable-avdevice \
 --disable-avfilter \
 --disable-postproc \
 --disable-swscale \
 --disable-everything \
 --enable-avcodec \
 --enable-avformat \
 --enable-avutil \
 --enable-swresample \
 --enable-version3 \
 --enable-zlib \
 --enable-mbedtls \
 --enable-protocol=file,http,https,tcp,tls,crypto,hls,pipe \
 --enable-demuxer=mov,hls,mpegts,mpjpeg,mjpeg,mp3,aac,matroska,flv \
 --enable-parser=h264,aac,mpegaudio,mjpeg \
 --enable-decoder=h264,aac,mp3,mp3float,mjpeg,pcm_s16le,pcm_u8 \
 --enable-bsf=h264_mp4toannexb,aac_adtstoasc

make -j"$(nproc)"
make install

for lib in libavformat.a libavcodec.a libswresample.a libavutil.a; do
 [[ -s "$prefix/lib/$lib" ]] || { echo "Missing $prefix/lib/$lib" >&2; exit 1; }
 arm-linux-gnueabihf-readelf -h "$prefix/lib/$lib" | awk '/Machine:/{n++; if($NF!="ARM") bad=1} END{exit (!n||bad)}'
done
echo "PASS: minimal static ARMv7 NEON FFmpeg built at $prefix"
