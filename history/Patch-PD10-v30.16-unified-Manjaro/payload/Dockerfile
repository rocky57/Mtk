FROM docker.io/library/debian:bookworm-slim
ENV DEBIAN_FRONTEND=noninteractive LC_ALL=C
RUN apt-get update -qq && apt-get install -y --no-install-recommends ca-certificates git gcc g++ make bc bison flex libssl-dev libelf-dev python3 xz-utils gzip cpio rsync file binutils gcc-arm-linux-gnueabihf libc6-dev-armhf-cross dpkg-dev && rm -rf /var/lib/apt/lists/*

RUN dpkg --add-architecture armhf && apt-get update -qq && apt-get install -y --no-install-recommends libjpeg62-turbo-dev:armhf libmpg123-dev:armhf && rm -rf /var/lib/apt/lists/*
