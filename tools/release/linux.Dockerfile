# What Updraft is built with on Linux. Debian 13: its Qt is the first one that is new enough, and packages run on it and on what is newer.
FROM debian:trixie
RUN apt-get update -q && apt-get install -y -q --no-install-recommends \
      build-essential cmake ninja-build pkg-config python3 git ca-certificates curl dpkg-dev file patchelf \
      qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-declarative-private-dev qt6-tools-dev qt6-l10n-tools qt6-svg-dev qt6-wayland \
      libgl-dev libopengl-dev libegl-dev libgles-dev libdrm-dev libva-dev libvulkan-dev doctest-dev \
      libboost-dev libcurl4-openssl-dev libssl-dev libsodium-dev libzstd-dev zlib1g-dev libpng-dev libpcre2-dev libpugixml-dev libutf8proc-dev \
      libidn2-dev libsqlite3-dev libpq-dev libvterm-dev libsecret-1-dev libpam0g-dev libsystemd-dev \
      libdbus-1-dev libpipewire-0.3-dev libei-dev libxkbcommon-dev libx11-dev libxext-dev libxtst-dev libxfixes-dev libxrandr-dev libxdamage-dev libxi-dev \
      libopus-dev libspeexdsp-dev libminiaudio-dev libpulse0 \
      libavcodec-dev libavutil-dev libswscale-dev \
      fonts-dejavu-core procps openssl qemu-utils dosfstools mtools \
    && rm -rf /var/lib/apt/lists/*
