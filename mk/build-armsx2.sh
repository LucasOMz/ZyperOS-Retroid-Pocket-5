#!/bin/sh
# Build the PlayStation 2 shelf's core, armsx2_libretro.so. Its shaders and its
# tables of games' fixes are inside it, so it needs no file but a BIOS.
#
# ARMSX2 is PCSX2 with its recompilers ported to 64-bit ARM; the commit is the
# one ROCKNIX's armsx2-sa package pins, its PlayStation 2 default on the
# SM8250 (read 2026-12-28). ROCKNIX runs its Qt program under a compositor,
# which ZyperOS has not; the same tree has a libretro core (pcsx2-libretro),
# built here, that draws on a context sharing the frontend's.
#
# Vulkan and OpenGL ES (USE_VULKAN, USE_GLES), Vulkan its own first choice. Its
# armsx2_renderer option says which, and one the frontend refuses is the other:
# where Diatom's port runs no Vulkan cores the core draws with OpenGL ES.
#
# Built with clang, the only compiler besides MSVC that PCSX2 supports (its
# cmake/BuildParameters.cmake says so), against a Buildroot output's sysroot
# and GCC runtime, so the core runs on the system it was built for. What that
# system has not (LZ4, SDL3, libpcap, plutovg, plutosvg, shaderc) is built static, in
# the versions of ARMSX2's own build-dependencies-runner.sh, and goes inside
# the core. For each CPU of ZYDEV_CPU, vendor/cores-<cpu>/; only the Retroid
# Pocket 5's (cortex-a77) was built.
#
# Usage: mk/build-armsx2.sh TOOLCHAIN_FILE CPU [work dir]
#   TOOLCHAIN_FILE  <Buildroot output>/host/share/buildroot/toolchainfile.cmake
#   CLANG=clang-20  the clang to use, its lld beside it (20 was used)
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TOOLCHAIN=${1:?usage: mk/build-armsx2.sh TOOLCHAIN_FILE CPU [work dir]}
CPU=${2:?usage: mk/build-armsx2.sh TOOLCHAIN_FILE CPU [work dir]}
SRC=${3:-/tmp/zyperos-armsx2}
VENDOR=${ZYPEROS_VENDOR:-$ROOT/vendor}
CLANG=${CLANG:-clang-20}
PIN=378e6bce00345886eb3f42851f8d8c8e7c29a99f   # ARMSX2/ARMSX2 v2.9.5, ROCKNIX's armsx2-sa pin

for t in git cmake ninja curl "$CLANG"; do
	command -v "$t" > /dev/null || { echo "need $t" >&2; exit 1; }
done
[ -f "$TOOLCHAIN" ] || { echo "no toolchain file $TOOLCHAIN" >&2; exit 1; }
HOST=$(cd "$(dirname "$TOOLCHAIN")/../.." && pwd)
GCC=$(ls "$HOST"/bin/*-linux-gnu-gcc | head -1)
TRIPLE=$(basename "$GCC" -gcc)
LLVM=$(dirname "$(readlink -f "$(command -v "$CLANG")")")

mkdir -p "$SRC/tree" "$SRC/dl"
cd "$SRC/tree"
if [ "$(git rev-parse HEAD 2> /dev/null)" != "$PIN" ]; then
	git init -q .
	git fetch -q --depth 1 https://github.com/ARMSX2/ARMSX2 "$PIN"
	git checkout -q FETCH_HEAD
fi
# mk/patches/armsx2-cross-build.patch  the cache line's size taken as given, as
#                                      the page's is, and no libudev in the core
# mk/patches/armsx2-gl-canvas.patch    on OpenGL the picture follows the internal
#                                      resolution and the frontend is told its
#                                      size, as on Vulkan: a core without Vulkan
#                                      said 640x448 at most, whatever it drew
# mk/patches/armsx2-cards-in-saves.patch  the memory cards in the frontend's save
#                                      directory (Saves/pcsx2/memcards)
# mk/patches/armsx2-says-no-start.patch  no BIOS is a game that did not load, and
#                                      a machine that did not start ends the
#                                      core: both were a black screen for good
# mk/patches/armsx2-carries-its-tables.patch  its table of games' fixes for
#                                      handhelds' GPUs inside the core beside the
#                                      main one, and no rows for the patches that
#                                      this build has not (below)
for p in armsx2-cross-build armsx2-gl-canvas armsx2-cards-in-saves armsx2-says-no-start \
         armsx2-carries-its-tables; do
	[ -f ".$p" ] && continue
	git apply "$ROOT/mk/patches/$p.patch"
	touch ".$p"
done

# get NAME URL SHA256: the archive, checked, unpacked in $SRC/NAME
get() {
	[ -d "$SRC/$1" ] && return
	curl -sSfL -o "$SRC/dl/$1.tar.gz" "$2"
	echo "$3  $SRC/dl/$1.tar.gz" | sha256sum -c --quiet
	mkdir "$SRC/$1.part"
	tar xf "$SRC/dl/$1.tar.gz" -C "$SRC/$1.part" --strip-components=1
	mv "$SRC/$1.part" "$SRC/$1"
}
GH=https://github.com
get lz4 $GH/lz4/lz4/releases/download/v1.10.0/lz4-1.10.0.tar.gz \
	537512904744b35e232912055ccf8ec66d768639ff3abe5788d90d792ec5f48b
get sdl3 $GH/libsdl-org/SDL/releases/download/release-3.2.26/SDL3-3.2.26.tar.gz \
	dad488474a51a0b01d547cd2834893d6299328d2e30f479a3564088b5476bae2
get pcap $GH/the-tcpdump-group/libpcap/archive/libpcap-1.10.5/libpcap-1.10.5.tar.gz \
	6cd9835338ca334b699b1217e2aee2b873463c76aafd19b8b9d4710554f025ac

# shaderc turns its Vulkan shaders to SPIR-V as a game starts; with the sources
# its own build pins, .github/workflows/scripts/linux/build-dependencies-qt.sh
get shaderc $GH/google/shaderc/archive/refs/tags/v2026.2.tar.gz \
	f924178e75e3293082481b25ed64d5e48a795b479dac3bd3c83d23070855df42
get glslang $GH/KhronosGroup/glslang/archive/275822a6261ee689aadb1da5f09a0ec2f058685c.tar.gz \
	971848a1cc639ce8dc244e778b17efe0f690e32ac398a75e31d1c67ad06d3e0a
get spirv-headers $GH/KhronosGroup/SPIRV-Headers/archive/58006c901d1d5c37dece6b6610e9af87fa951375.tar.gz \
	a6cb1b300bb8171795e116457e858e555334749f9cacaed8068ae0ef8681110c
get spirv-tools $GH/KhronosGroup/SPIRV-Tools/archive/6337eb62cadd7d124ac6789bf39c0f71148f0a73.tar.gz \
	e156be0bd81c8812f1bff8e520422bfa9df61b3045587b9eb483185f1074a7b2

# clang on the Buildroot output: its sysroot, and its GCC's libgcc and libstdc++
DEPS="$SRC/deps-$CPU"
cat > "$SRC/clang-$CPU.cmake" <<END
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_SYSROOT "$("$GCC" -print-sysroot)")
set(CMAKE_C_COMPILER "$LLVM/clang")
set(CMAKE_CXX_COMPILER "$LLVM/clang++")
set(CMAKE_C_COMPILER_TARGET $TRIPLE)
set(CMAKE_CXX_COMPILER_TARGET $TRIPLE)
set(CMAKE_ASM_COMPILER_TARGET $TRIPLE)
set(CMAKE_AR "$LLVM/llvm-ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "$LLVM/llvm-ranlib" CACHE FILEPATH "")
set(GCC_DIR "--gcc-install-dir=$(dirname "$("$GCC" -print-libgcc-file-name)")")
set(CMAKE_C_FLAGS_INIT "\${GCC_DIR} -mcpu=$CPU")
set(CMAKE_CXX_FLAGS_INIT "\${GCC_DIR} -mcpu=$CPU")
set(CMAKE_ASM_FLAGS_INIT "\${GCC_DIR} -mcpu=$CPU")
foreach(k EXE SHARED MODULE)
	set(CMAKE_\${k}_LINKER_FLAGS_INIT "\${GCC_DIR} -fuse-ld=lld")
endforeach()
set(CMAKE_FIND_ROOT_PATH "$DEPS" "\${CMAKE_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(PKG_CONFIG_EXECUTABLE "$HOST/bin/pkg-config" CACHE FILEPATH "")
END

# dep NAME SOURCE [cmake options]
dep() {
	[ -f "$DEPS/.$1" ] && return
	_n=$1; _s=$2; shift 2
	cmake -G Ninja -S "$_s" -B "$SRC/build-$CPU-$_n" -DCMAKE_TOOLCHAIN_FILE="$SRC/clang-$CPU.cmake" \
		-DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEPS" -DCMAKE_STAGING_PREFIX="$DEPS" \
		-DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=OFF \
		-DCMAKE_POLICY_VERSION_MINIMUM=3.5 "$@"
	cmake --build "$SRC/build-$CPU-$_n" --target install
	touch "$DEPS/.$_n"
}
dep lz4 "$SRC/lz4/build/cmake" -DBUILD_STATIC_LIBS=ON -DLZ4_BUILD_CLI=OFF -DLZ4_BUILD_LEGACY_LZ4C=OFF
# The core uses SDL3's names and types only: its pads and its sound are Diatom's
dep sdl3 "$SRC/sdl3" -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_VIDEO=OFF -DSDL_AUDIO=ON -DSDL_POWER=OFF \
	-DSDL_SENSOR=OFF -DSDL_CAMERA=OFF -DSDL_DIALOG=OFF -DSDL_TRAY=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_UNIX_CONSOLE_BUILD=ON
dep pcap "$SRC/pcap" -DDISABLE_DBUS=ON -DDISABLE_RDMA=ON -DDISABLE_DAG=ON -DDISABLE_SEPTEL=ON \
	-DDISABLE_SNF=ON -DDISABLE_TC=ON -DDISABLE_NETMAP=ON -DDISABLE_DPDK=ON -DDISABLE_BLUETOOTH=ON \
	-DDISABLE_LINUX_USBMON=ON -DBUILD_WITH_LIBNL=OFF -DENABLE_REMOTE=OFF
dep plutovg "$SRC/tree/3rdparty/plutovg" -DPLUTOVG_BUILD_EXAMPLES=OFF
dep plutosvg "$SRC/tree/3rdparty/plutosvg" -DPLUTOSVG_ENABLE_FREETYPE=ON -DPLUTOSVG_BUILD_EXAMPLES=OFF

for t in glslang spirv-headers spirv-tools; do ln -sfn "$SRC/$t" "$SRC/shaderc/third_party/$t"; done
dep shaderc "$SRC/shaderc" -DSHADERC_SKIP_TESTS=ON -DSHADERC_SKIP_EXAMPLES=ON -DSHADERC_SKIP_COPYRIGHT_CHECK=ON \
	-DSPIRV_SKIP_EXECUTABLES=ON -DENABLE_GLSLANG_BINARIES=OFF -DSPIRV_SKIP_TESTS=ON
rm -f "$DEPS"/lib/libshaderc_shared.so*

# No patches.zip (ARMSX2_EMBED_PATCHES): the widescreen and no-interlacing
# patches are thousands of players' files (PCSX2/pcsx2_patches), with no license
# in their repository, and the build would fetch whatever is newest that day.
# HOST_PAGE_SIZE and HOST_CACHE_LINE_SIZE: the handheld's, which the build
# would otherwise measure on this machine
cmake -G Ninja -S . -B "$SRC/build-$CPU" -DCMAKE_TOOLCHAIN_FILE="$SRC/clang-$CPU.cmake" \
	-DCMAKE_BUILD_TYPE=Release -DARMSX2_VERSION=2.9.5 \
	-DENABLE_LIBRETRO=ON -DENABLE_QT_UI=OFF -DENABLE_SDL_FRONTEND=OFF -DENABLE_GSRUNNER=OFF \
	-DENABLE_TESTS=OFF -DENABLE_RECOMPILER_TEST_HOOKS=OFF -DENABLE_SETCAP=OFF -DUSE_BACKTRACE=OFF \
	-DX11_API=OFF -DWAYLAND_API=OFF -DUSE_VULKAN=ON -DUSE_OPENGL=ON -DUSE_GLES=ON \
	-DLTO_PCSX2_CORE=ON -DARMSX2_EMBED_PATCHES=OFF -DHOST_PAGE_SIZE=4096 -DHOST_CACHE_LINE_SIZE=64 \
	-DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON
cmake --build "$SRC/build-$CPU" --target pcsx2-libretro

mkdir -p "$VENDOR/cores-$CPU"
"$LLVM/llvm-strip" --strip-unneeded -o "$VENDOR/cores-$CPU/armsx2_libretro.so" \
	"$(find "$SRC/build-$CPU" -name armsx2_libretro.so | head -1)"
sh "$ROOT/mk/core-stamp.sh" write armsx2 "$VENDOR" "$CPU"
echo "  built  armsx2 ($PIN) for $CPU"
