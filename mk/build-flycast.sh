#!/bin/sh
# Build the Dreamcast core, flycast27: Flycast 2.7's own libretro core, which
# NAOMI and Atomiswave run on too. Until 1.1.3 it was flycast2021, a fork of
# 2021.
#
# Three patches of ours: with mk/patches/flycast27-card-in-states.patch a save
# state leaves the memory card as it is, and with mk/patches/flycast27-pads.patch
# the first pad has its memory card and its vibration pack also where the other
# three are not named. With mk/patches/flycast27-shared-pictures.patch the
# player chooses OpenGL ES or Vulkan, and Vulkan's pictures are images that
# Diatom shows. The fork's four are not needed: Flycast 2.7 clears its
# disc list as a game is unloaded (shell/libretro/libretro.cpp,
# retro_unload_game), closes the console's memory in /dev/shm
# (core/linux/posix_vmem.cpp), keeps the drive busy for a second after a disc
# goes in (core/imgread/common.cpp, insertDisk), and links as it is.
#
# The core has its own C++ library inside and shows retro_ names alone. With
# all of its names open, the loader joins its C++ library with the one that
# the GL driver brings into Diatom, and a number read from a stream is 0: no
# .gdi opens ("Invalid track count: 0").
#
# Its memory cards are the fork's files, Bios/dc/vmu_save_A1.bin. Its save
# states are not the fork's: it refuses any older than its V16
# (core/serialize.cpp), and the fork wrote V13.
#
# Its defaults are for a fast machine, where the fork's were a small one's.
# src/coreopts.c gives it the fork's. OpenGL ES and Vulkan, whose shaders
# glslang compiles inside the core.
#
# The source is the v2.7 tag at its commit, with the six submodules a
# libretro build on Linux with Vulkan reads, at the commits the tree records; git checks
# every object by its hash. The result is checked before it is installed: no
# unversioned undefined symbol (it would not dlopen), no name shown but
# retro_, and no glibc newer than 2.35.
#
# Usage: mk/build-flycast.sh [work dir]
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${1:-/tmp/zyperos-flycast}
TAG=v2.7
PIN=5aa091fde632fb332c8d8c34e280d62dc951954c   # flyinghead/flycast, v2.7
SHA=f0da66601cc9655129b54b90356dec97f0fdd4886151b9f2b6b06f65a42dd786

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
command -v git    >/dev/null || { echo "need git" >&2; exit 1; }
docker build --platform linux/arm64 -q -f "$ROOT/mk/flycast.Dockerfile" -t zyperos-flycast "$ROOT/mk" >/dev/null

[ -d "$SRC/.git" ] || git clone -q --no-checkout --depth 1 --branch "$TAG" https://github.com/flyinghead/flycast.git "$SRC"
git -C "$SRC" -c advice.detachedHead=false checkout -q --force "$PIN"
git -C "$SRC" clean -q -dffx
[ "$(git -C "$SRC" rev-parse HEAD)" = "$PIN" ] || { echo "!! Flycast is not at $PIN" >&2; exit 1; }
git -C "$SRC" submodule update -q --init --force --depth 1 -- core/deps/asio core/deps/libchdr core/deps/tinygettext \
	core/deps/Vulkan-Headers core/deps/VulkanMemoryAllocator core/deps/glslang
git -C "$SRC/core/deps/tinygettext" submodule update -q --init --force --depth 1 --recursive
patch -s -p1 -d "$SRC" < "$ROOT/mk/patches/flycast27-card-in-states.patch"
patch -s -p1 -d "$SRC" < "$ROOT/mk/patches/flycast27-pads.patch"
patch -s -p1 -d "$SRC" < "$ROOT/mk/patches/flycast27-shared-pictures.patch"

# A copy, since cmake writes into the source
docker run --rm --platform linux/arm64 -v "$SRC:/in:ro" -v "$SRC-out:/out" zyperos-flycast bash -c '
set -e
cp -a /in /work
git config --global --add safe.directory /work 2>/dev/null || true
F="-O3 -march=armv8-a+crc -mtune=cortex-a35"
echo "{ global: retro_*; local: *; };" > /tmp/retro.map
cmake -S /work -B /tmp/b -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DLIBRETRO=ON \
	-DUSE_GLES=ON -DUSE_VULKAN=ON -DUSE_OPENMP=OFF -DUSE_HOST_LIBZIP=OFF \
	-DCMAKE_C_COMPILER=gcc-12 -DCMAKE_CXX_COMPILER=g++-12 \
	-DCMAKE_C_FLAGS_RELEASE="$F -DNDEBUG" -DCMAKE_CXX_FLAGS_RELEASE="$F -DNDEBUG" \
	-DCMAKE_SHARED_LINKER_FLAGS="-static-libstdc++ -static-libgcc -Wl,--version-script=/tmp/retro.map" >/dev/null
cmake --build /tmp/b -j4 >/dev/null
so=$(find /tmp/b -name flycast_libretro.so | head -1)
strip --strip-unneeded "$so"
[ -z "$(nm -D -u "$so" | grep -v " w " | grep -v "@")" ] \
  || { echo "!! undefined symbols - the core will not dlopen" >&2; exit 1; }
[ -z "$(nm -D --defined-only "$so" | grep -v " retro_")" ] \
  || { echo "!! it shows more than its retro_ names" >&2; exit 1; }
newest=$(objdump -T "$so" | grep -o "GLIBC_[0-9.]*" | sort -V | tail -1)
[ "$(printf "%s\nGLIBC_2.35\n" "$newest" | sort -V | tail -1)" = GLIBC_2.35 ] \
  || { echo "!! needs $newest, newer than 2.35" >&2; exit 1; }
cp "$so" /out/flycast_libretro.so
'
SO=$SRC-out/flycast_libretro.so
GOT=$(shasum -a 256 "$SO" | cut -d' ' -f1)
if [ "$GOT" != "$SHA" ]; then
	echo "!! flycast27 sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image or the source changed. Verify the core, then" >&2
	echo "  update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores"
cp "$SO" "$ROOT/vendor/cores/flycast27_libretro.so"
# Which patch is in it, for mk/payload.sh to hold it to (mk/core-stamp.sh)
sh "$ROOT/mk/core-stamp.sh" write flycast27
echo "  built  flycast27 ($PIN)"
echo "  sha256 $GOT"
