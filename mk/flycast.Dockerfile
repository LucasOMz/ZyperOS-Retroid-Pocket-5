# The image mk/build-flycast.sh builds the Dreamcast core in: Ubuntu 22.04 on
# arm64, GCC 12 and CMake 3.22, the oldest that Flycast 2.7 takes, so not
# mk/flycast2021.Dockerfile's bullseye, which the other cores build in. A core
# from here asks for glibc 2.35, and every handheld's system is Buildroot
# 2026.02's glibc 2.42. git is here for the core's version, which each save
# state carries. The base and the archive's day are mk/pcsx-rearmed.Dockerfile's.
#
#   docker build --platform linux/arm64 -f mk/flycast.Dockerfile -t zyperos-flycast mk
FROM ubuntu:22.04@sha256:9abcaffc92a5279fff3a6a41635c0800ea33e528425fb389658806476e7defde
ARG UBUNTU_SNAPSHOT=20261117T150000Z
RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && for suite in jammy jammy-updates jammy-security; do \
           echo "deb https://snapshot.ubuntu.com/ubuntu/${UBUNTU_SNAPSHOT} $suite main universe"; \
       done > /etc/apt/sources.list
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        gcc-12 g++-12 libc6-dev make cmake git pkg-config binutils libgles-dev libegl-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
