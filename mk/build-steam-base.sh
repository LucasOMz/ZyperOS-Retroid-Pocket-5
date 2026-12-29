#!/bin/sh
# Build ZyperOS/steam/base.sqsh, the system Steam runs in on the Retroid Pocket 5
# (sd/rp5/steam/Steam.sh): Ubuntu 26.04 for 64-bit ARM, as few of its packages
# as Valve's client, Xwayland, PulseAudio and udev want, and gamescope. Nothing
# of Valve's client is in it: the handheld downloads that from Valve.
#
# gamescope is the commit ROCKNIX's package pins, with ROCKNIX's patches
# (mk/patches/gamescope, read 2026-12-28), which turn the picture for this
# panel. Its wlroots and libliftoff are Ubuntu's source archives of the versions
# its submodules ask for; libdisplay-info is Ubuntu's own. The graphics driver is
# mk/build-steam-mesa.sh's, which this runs.
#
# Everything runs as arm64 code, under qemu on another machine: root,
# mmdebstrap, squashfs-tools, and qemu-aarch64 registered in binfmt_misc.
#
# Usage: STEAMUI_CC=<plastron's rp5 output>/host/bin/aarch64-linux-gcc \
#        mk/build-steam-base.sh WORK_DIR
# makes WORK_DIR/base.sqsh and WORK_DIR/steamui, the screen of the first start,
# which ZyperOS's own system runs and so its own compiler builds. Both go in
# vendor/steam-rp5, where mk/payload.sh takes them from.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
W=${1:?usage: mk/build-steam-base.sh WORK_DIR}
MIRROR=http://ports.ubuntu.com/ubuntu-ports
POOL=http://archive.ubuntu.com/ubuntu/pool/universe
PIN=6867f509874f9bc52e12d6f4c4596cdf0d5be6b4     # gamescope 3.16.31, ROCKNIX's pin
RESHADE=696b14cd6006ae9ca174e6164450619ace043283
VKROOTS=5106d8a0df95de66cc58dc1ea37e69c99afc9540
SPIRV=d790ced752b5bfc06b6988baadef6eb2d16bdf96
mkdir -p "$W" && W=$(cd "$W" && pwd)
cd "$W"

RUN=ca-certificates,xwayland,mesa-vulkan-drivers,libgl1-mesa-dri,libegl1,libegl-mesa0,libgles2,libglx-mesa0,libgl1,vulkan-tools,udev,dbus,pulseaudio,pulseaudio-utils,libasound2-plugins,alsa-utils,curl,xz-utils,unzip,bubblewrap,libluajit-5.1-2,libsdl2-2.0-0,libxres1,libxmu6,libxtst6,libxxf86vm1,libxcomposite1,libxcursor1,libxdamage1,libxrender1,libxi6,libdecor-0-0,libinput10,libxkbcommon0,libpixman-1-0,libxcb-ewmh2,libxcb-icccm4,libxcb-res0,libxcb-composite0,libxcb-errors0,libxcb-keysyms1,libseat1,libdisplay-info3,libliftoff0,libwayland-server0,libnss3,libnspr4,fonts-noto-core,xdg-user-dirs,zstd,locales,e2fsprogs,libgtk2.0-0t64,libxinerama1,libatk1.0-0t64,libatk-bridge2.0-0t64,libatspi2.0-0t64,libcups2t64,libnm0,libopenal1,libpipewire-0.3-0t64,libusb-1.0-0,libpci3,lsof,pciutils
if [ ! -d rootfs ]; then
	mmdebstrap --variant=minbase --architectures=arm64 --components=main,universe \
		--aptopt='APT::Install-Recommends "false"' \
		--dpkgopt='path-exclude=/usr/share/man/*' --dpkgopt='path-exclude=/usr/share/doc/*' \
		--dpkgopt='path-include=/usr/share/doc/*/copyright' --dpkgopt='path-exclude=/usr/share/locale/*' \
		--include=$RUN resolute rootfs.new $MIRROR
	mv rootfs.new rootfs
fi

fetch() { # DIR URL COMMIT
	[ "$(git -C "$1" rev-parse HEAD 2> /dev/null)" = "$3" ] && return
	mkdir -p "$1"
	git -C "$1" init -q
	git -C "$1" fetch -q --depth 1 "$2" "$3"
	git -C "$1" checkout -q FETCH_HEAD
}
archive() { # DIR URL SHA256
	[ -d "$1" ] && [ -f "$1/meson.build" ] && return
	mkdir -p "$1"
	curl -fsSL -o "$W/archive" "$2"
	echo "$3  $W/archive" | sha256sum -c - > /dev/null
	tar xf "$W/archive" -C "$1" --strip-components=1
}
if [ ! -f gamescope/.patched ]; then
	fetch gamescope https://github.com/ValveSoftware/gamescope $PIN
	fetch gamescope/src/reshade https://github.com/Joshua-Ashton/reshade $RESHADE
	fetch gamescope/subprojects/vkroots https://github.com/Joshua-Ashton/vkroots $VKROOTS
	fetch gamescope/thirdparty/SPIRV-Headers https://github.com/KhronosGroup/SPIRV-Headers $SPIRV
	archive gamescope/subprojects/libliftoff $POOL/libl/libliftoff/libliftoff_0.5.0.orig.tar.xz \
		ccb6db68a3262c28be96e5cd5b3b7d2b84a57876c736f887e978d31645e8d1f8
	archive gamescope/subprojects/wlroots $POOL/w/wlroots/wlroots_0.20.2.orig.tar.bz2 \
		20c37b521dc3054b6e9627b79bdd45fc716db9ebc58bdf97e57e84d04b04610f
	(cd gamescope && meson subprojects download glm stb)
	for p in "$ROOT"/mk/patches/gamescope/*.patch; do
		patch -s -p1 -d gamescope < "$p"
	done
	touch gamescope/.patched
fi

# Compiled in a copy of the system with the tools in it, by this computer's apt
[ -d dev ] || cp -a rootfs dev
cat > apt.conf <<- EOF
	Dir "$W/dev";
	Dir::Etc::TrustedParts "/usr/share/keyrings";
	Dir::Bin::dpkg "/usr/bin/dpkg";
	DPkg::Chroot-Directory "$W/dev";
	APT::Architecture "arm64";
	APT::Architectures { "arm64"; };
	APT::Install-Recommends "false";
	APT::Sandbox::User "root";
EOF
export APT_CONFIG="$W/apt.conf" DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get -y install g++ meson ninja-build pkgconf glslang-tools wayland-protocols libwayland-dev libdrm-dev \
	libinput-dev libxkbcommon-dev libpixman-1-dev libcap-dev libluajit-5.1-dev libdecor-0-dev \
	libseat-dev libdisplay-info-dev libsdl2-dev hwdata libudev-dev libx11-dev libxdamage-dev \
	libxcomposite-dev libxcursor-dev libxrender-dev libxext-dev libxfixes-dev libxxf86vm-dev \
	libxtst-dev libxres-dev libxmu-dev libxi-dev libx11-xcb-dev libxcb1-dev libxcb-composite0-dev \
	libxcb-ewmh-dev libxcb-icccm4-dev libxcb-res0-dev libxcb-xfixes0-dev libxcb-render0-dev \
	libxcb-shm0-dev libxcb-errors-dev libxcb-xinput-dev libvulkan-dev libgbm-dev libegl-dev libgles-dev libglib2.0-dev git \
	libglvnd-dev libglvnd-core-dev libwayland-egl-backend-dev libxcb-glx0-dev libxcb-dri2-0-dev libxcb-dri3-dev \
	libxcb-present-dev libxcb-sync-dev libxcb-randr0-dev libxcb-keysyms1-dev libxcb-shape0-dev \
	libxshmfence-dev libexpat1-dev libzstd-dev
unset APT_CONFIG
[ -d dev/src ] || cp -a gamescope dev/src
N="-Wno-error=unused-variable -Wno-error=unused-but-set-variable -Wno-error=return-type"   # ROCKNIX's
chroot dev /usr/bin/env LANG=C.UTF-8 sh -c "cd /src && { [ -d build ] || meson setup build \
	--prefix=/usr --buildtype=release --wrap-mode=nodownload \
	--force-fallback-for=wlroots,libliftoff,vkroots,glm,stb \
	-Dc_args='$N' -Dcpp_args='$N' -Ddrm_backend=enabled -Dpipewire=disabled \
	-Denable_openvr_support=false -Davif_screenshots=disabled -Dbenchmark=disabled \
	-Dinput_emulation=disabled -Drt_cap=enabled -Denable_tests=false -Dsdl2_backend=enabled; } &&
	ninja -C build && DESTDIR=/out meson install -C build --skip-subprojects"

rm -rf "${W:?}/image"
cp -a rootfs image
cp -a dev/out/. image/
mkdir -p image/usr/lib/zyperos-steam image/usr/bin/steamos-polkit-helpers image/usr/share/doc/gamescope
install -m 755 "$ROOT/sd/rp5/steam/steam-session" "$ROOT/sd/rp5/steam/steam-install" image/usr/lib/zyperos-steam/
cp "$ROOT/sd/rp5/steam/steam-net.c" dev/src/
chroot dev sh -c 'cc -O2 -Wall -Wextra -o /src/steam-net /src/steam-net.c $(pkg-config --cflags --libs gio-2.0 gio-unix-2.0)'
install -m 755 dev/src/steam-net image/usr/lib/zyperos-steam/
mkdir -p image/etc/dbus-1/system.d image/etc/udev/rules.d
install -m 644 "$ROOT/sd/rp5/steam/steam-net.conf" image/etc/dbus-1/system.d/
install -m 644 "$ROOT/sd/rp5/steam/90-retroid-pad.rules" image/etc/udev/rules.d/
install -m 644 "$ROOT/sd/rp5/steam/registry.vdf" image/usr/lib/zyperos-steam/
install -m 644 "$ROOT/sd/rp5/steam/zyperos-pulse.pa" image/etc/
install -m 755 "$ROOT/sd/rp5/steam/steamos-session-select" image/usr/bin/
cp gamescope/LICENSE image/usr/share/doc/gamescope/copyright
# The graphics driver, ROCKNIX's Mesa for this chip and not Ubuntu's
"$ROOT/mk/build-steam-mesa.sh" "$W"
: > image/etc/asound.conf
printf '127.0.0.1\tlocalhost\n::1\tlocalhost\n' > image/etc/hosts
# The locale the client asks for by name
chroot image localedef -i en_US -f UTF-8 en_US.UTF-8
rm -rf "$W"/image/var/cache/apt/* "$W"/image/var/lib/apt/lists/*
rm -f base.sqsh
mksquashfs image base.sqsh -comp zstd -Xcompression-level 19 -b 1M -noappend -quiet
${STEAMUI_CC:?the C compiler of plastron for the handheld} -O2 -Wall -Wextra -o steamui \
	"$ROOT/sd/rp5/steam/steamui.c" -lSDL2 -lSDL2_ttf
ls -l base.sqsh steamui
