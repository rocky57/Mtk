FROM docker.io/library/debian:bookworm-slim
LABEL org.tabletos.pd10.media-revision="5"
ENV DEBIAN_FRONTEND=noninteractive LC_ALL=C
RUN apt-get update -qq && apt-get install -y --no-install-recommends ca-certificates git gcc g++ make bc bison flex libssl-dev libelf-dev python3 xz-utils gzip cpio rsync file binutils gcc-arm-linux-gnueabihf libc6-dev-armhf-cross dpkg-dev && rm -rf /var/lib/apt/lists/*

RUN dpkg --add-architecture armhf && apt-get update -qq && apt-get install -y --no-install-recommends libjpeg62-turbo-dev:armhf libpng-dev:armhf zlib1g-dev:armhf libmpg123-dev:armhf libmbedtls-dev:armhf && rm -rf /var/lib/apt/lists/*

# Bookworm libmpg123-dev:armhf ships only the shared library, not .a.
COPY build-mpg123-static.sh /tmp/pd10-build-mpg123-static.sh
COPY enable-debian-sources.sh /tmp/pd10-enable-debian-sources.sh
RUN bash /tmp/pd10-build-mpg123-static.sh && rm -f /tmp/pd10-build-mpg123-static.sh /tmp/pd10-enable-debian-sources.sh
# Catch real ARM linker/API errors while creating the cached toolchain,
# before running the kernel builder or changing the existing build tree.
COPY build-media.sh media/pd10-media.c media/pd10-pcm-resample.h media/pd10-photo.h /tmp/pd10-media-preflight/
RUN bash /tmp/pd10-media-preflight/build-media.sh /tmp/pd10-media-preflight/pd10-media.c /tmp/pd10-media-preflight/pd10-media && rm -rf /tmp/pd10-media-preflight
