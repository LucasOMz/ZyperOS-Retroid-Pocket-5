#!/bin/sh
# The graphics driver of Steam's system on the Retroid Pocket 5, in place of
# Ubuntu's: the Mesa ROCKNIX runs on this chip, with its patches
# (mk/patches/mesa-turnip and sd/rp5/steam/01-rocknix-turnip.conf, its
# packages/graphics/mesa, read 2026-12-29), and the Adreno's drivers alone.
# What Ubuntu's has not, and gamescope said so on the unit, is
# VK_QCOM_rotated_copy_commands: this panel is mounted turned, and without it
# gamescope cannot turn a picture with a copy and draws it whole again.
# Turnip's choice of how to draw a pass (autotune) is ROCKNIX's as well.
#
# mk/build-steam-base.sh runs it, over the folders it made. Compiled by this
# computer's clang against WORK_DIR/dev, the system with the headers in it:
# clang, lld, llvm, bison, flex, glslang, python3 with venv, and
# qemu-aarch64 in binfmt_misc.
#
# Usage: mk/build-steam-mesa.sh WORK_DIR
# builds in WORK_DIR/mesa and changes WORK_DIR/image
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
W=$(cd "${1:?usage: mk/build-steam-mesa.sh WORK_DIR}" && pwd)
V=26.2.4 # ROCKNIX's
SUM=bce5f7fbebb934373b86c999a064d52fb5065878dc57f287f95346648ec832e9
L=usr/lib/aarch64-linux-gnu
[ -d "$W/dev/usr/include" ] && [ -d "$W/image/$L" ] ||
	{ echo "build-steam-mesa: no dev and image in $W; run mk/build-steam-base.sh" >&2; exit 1; }
mkdir -p "$W/mesa"
cd "$W/mesa"

if [ ! -f mesa-$V/.patched ]; then
	rm -rf mesa-$V
	curl -fsSLO https://archive.mesa3d.org/mesa-$V.tar.xz
	echo "$SUM  mesa-$V.tar.xz" | sha256sum -c -
	tar xf mesa-$V.tar.xz
	rm mesa-$V.tar.xz
	for p in "$ROOT"/mk/patches/mesa-turnip/*.patch; do
		patch -s -p1 -d mesa-$V < "$p"
	done
	touch mesa-$V/.patched
fi

# Mesa's own tools: a meson and a wayland-scanner newer than a computer may have
[ -x py/bin/meson ] || { python3 -m venv py && py/bin/pip -q install 'meson>=1.4' mako pyyaml packaging setuptools; }
cat > py/bin/wayland-scanner <<- E1
	#!/bin/sh
	exec "$W/dev/lib/ld-linux-aarch64.so.1" --library-path "$W/dev/$L" "$W/dev/usr/bin/wayland-scanner" "\$@"
E1
chmod 755 py/bin/wayland-scanner
PATH=$W/mesa/py/bin:$PATH
export PATH
cat > cross.ini <<- E2
	[constants]
	root = '$W/dev'
	f = ['--target=aarch64-linux-gnu', '--sysroot=' + root, '-mcpu=cortex-a76']
	[binaries]
	c = 'clang'
	cpp = 'clang++'
	ar = 'llvm-ar'
	strip = 'llvm-strip'
	pkg-config = 'pkg-config'
	[built-in options]
	c_args = f
	cpp_args = f
	c_link_args = f + ['-fuse-ld=lld']
	cpp_link_args = f + ['-fuse-ld=lld']
	[properties]
	sys_root = root
	pkg_config_libdir = root + '/$L/pkgconfig:' + root + '/usr/share/pkgconfig'
	[host_machine]
	system = 'linux'
	cpu_family = 'aarch64'
	cpu = 'aarch64'
	endian = 'little'
E2
printf "[binaries]\nwayland-scanner = '%s'\n" "$W/mesa/py/bin/wayland-scanner" > native.ini
[ -f b/build.ninja ] || meson setup b mesa-$V --cross-file cross.ini --native-file native.ini \
	--prefix=/usr --libdir=lib/aarch64-linux-gnu --buildtype=release -Db_ndebug=true --wrap-mode=nodownload \
	-Dgallium-drivers=freedreno -Dvulkan-drivers=freedreno -Dplatforms=x11,wayland -Dglx=dri \
	-Dglvnd=enabled -Dgbm=enabled -Degl=enabled -Dopengl=true -Dgles1=enabled -Dgles2=enabled \
	-Dllvm=disabled -Dvalgrind=disabled -Dlibunwind=disabled -Dlmsensors=disabled -Dbuild-tests=false \
	-Dgallium-va=disabled -Dshader-cache=enabled -Dmicrosoft-clc=disabled -Dgallium-rusticl=false
ninja -C b
rm -rf "${W:?}/mesa/out"
DESTDIR=$W/mesa/out meson install -C b --no-rebuild > /dev/null
rm -rf out/usr/include out/$L/pkgconfig
find out -name '*.so*' -type f -exec llvm-strip {} +

# Ubuntu's out, every file of its Mesa's packages but the licenses and the
# name libglvnd looks for, and the LLVM only they use
cd "$W/image"
for p in mesa-vulkan-drivers mesa-libgallium libgl1-mesa-dri libegl-mesa0 libglx-mesa0 libgbm1 libllvm; do
	cat var/lib/dpkg/info/$p*.list
done | sort -u | grep -v -e '^/usr/share/doc/' -e /libGLX_indirect | while read -r f; do
	[ -d ".$f" ] && [ ! -L ".$f" ] || rm -f ".$f"
done
cp -a "$W/mesa/out/." .
install -m 644 "$ROOT/sd/rp5/steam/01-rocknix-turnip.conf" usr/share/drirc.d/
mkdir -p usr/share/doc/mesa-turnip
cp "$W/mesa/mesa-$V/docs/license.rst" usr/share/doc/mesa-turnip/copyright
# Whole: every library of it finds its own, and nobody looks for the LLVM
rm -f "$W"/mesa/needs
find "$W/mesa/out" -name '*.so*' -type f | while read -r f; do
	chroot "$W/image" ldd "${f#"$W/mesa/out"}" | grep 'not found' >> "$W/mesa/needs" || :
done
find usr/bin usr/lib -type f \( -perm -100 -o -name '*.so*' \) -exec llvm-readelf -d {} + 2> /dev/null |
	grep -o 'NEEDED.*libLLVM.*' >> "$W/mesa/needs" || :
[ ! -s "$W/mesa/needs" ] || { cat "$W/mesa/needs" >&2; exit 1; }
