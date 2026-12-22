# Real desktops without a screen, for trying the Wayland backend. Build a target: gnome, kde or wlroots.
# The base has Updraft's build libraries for Debian 13 (see README.md).
ARG BASE=updraft-desk-linux
FROM ${BASE} AS common
RUN apt-get update -q && apt-get install -y -q --no-install-recommends \
      dbus dbus-daemon dbus-user-session dbus-x11 pipewire pipewire-bin wireplumber xdg-desktop-portal xdg-utils foot fonts-dejavu-core \
      libgl1-mesa-dri libegl1 libegl-mesa0 libgbm1 python3 python3-gi python3-dbus gir1.2-glib-2.0 libglib2.0-bin \
      xkb-data procps psmisc libcap2-bin wayland-utils mesa-utils-bin at-spi2-core python3-pyatspi imagemagick strace && rm -rf /var/lib/apt/lists/* && apt-get clean
RUN useradd -m -u 1000 tester && mkdir -p /run/dbus

FROM common AS gnome
RUN apt-get update -q && apt-get install -y -q --no-install-recommends gnome-shell gnome-settings-daemon gsettings-desktop-schemas xdg-desktop-portal-gnome adwaita-icon-theme xwayland && rm -rf /var/lib/apt/lists/* && apt-get clean
RUN for f in $(getcap -r /usr/bin /usr/lib /usr/libexec 2>/dev/null | cut -d' ' -f1); do setcap -r "$f"; done

FROM common AS kde
RUN apt-get update -q && apt-get install -y -q --no-install-recommends kwin-wayland kwin-common libkf6service-bin xdg-desktop-portal-kde plasma-integration breeze qt6-wayland \
      qml6-module-org-kde-kirigami qml6-module-org-kde-desktop plasma-workspace xwayland && rm -rf /var/lib/apt/lists/* && apt-get clean
RUN for f in $(getcap -r /usr/bin /usr/lib /usr/libexec 2>/dev/null | cut -d' ' -f1); do setcap -r "$f"; done

# xdg-desktop-portal-wlr shares nothing when the compositor has no graphics device: it wants a DMA-BUF format even where it then
# uses shared memory. This one, for XDPW=shm, leaves out that one condition.
FROM common AS xdpw-shm
RUN sed -i 's/^Types: deb$/Types: deb deb-src/' /etc/apt/sources.list.d/debian.sources && apt-get update -q \
      && apt-get install -y -q --no-install-recommends dpkg-dev && apt-get build-dep -y -q xdg-desktop-portal-wlr \
      && cd /tmp && apt-get source -q xdg-desktop-portal-wlr && cd xdg-desktop-portal-wlr-*/ \
      && sed -i 's/(cast->ctx->state->screencast_version >= 3 &&/(false \&\&/' src/screencast/screencast.c && grep -q '(false &&' src/screencast/screencast.c \
      && meson setup b && ninja -C b && cp b/xdg-desktop-portal-wlr /xdpw-shm

FROM common AS wlroots
RUN apt-get update -q && apt-get install -y -q --no-install-recommends sway xdg-desktop-portal-wlr xdg-desktop-portal-gtk grim wtype swaybg && rm -rf /var/lib/apt/lists/* && apt-get clean
COPY --from=xdpw-shm /xdpw-shm /usr/local/libexec/xdpw-shm
