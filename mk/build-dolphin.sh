#!/bin/sh
# Build the GameCube shelf's core, dolphin_libretro.so, and the files it reads
# from Bios/dolphin-emu/Sys (Dolphin's Data/Sys: the console's two fonts, the
# DSP's coefficients, the game fixes in GameSettings, the shaders).
#
# libretro's Dolphin at the commit ROCKNIX's dolphin-lr package pins (read
# 2026-12-28), with the submodules it builds from at the commits its tree
# records. Its libretro build turns off its windows, its own sound and pads,
# its network parts and its updates (CMakeLists.txt, "if(LIBRETRO)").
#
# Built with plastron's own toolchain, a Buildroot output's toolchain file:
# Dolphin is C++23 and needs GCC 14 or newer, which mk/cmake-cores.Dockerfile
# (GCC 10) has not. So the core runs on the system it was built for, whose
# libstdc++ and Mesa it links. For each CPU of ZYDEV_CPU, vendor/cores-<cpu>/;
# only the Retroid Pocket 5's (cortex-a77) was built. -mno-outline-atomics as
# ROCKNIX has it.
#
# With OpenGL ES and Vulkan both in it; Diatom gives a core OpenGL ES 3 where
# its port runs no Vulkan cores. One patch of ours,
# mk/patches/dolphin-renderer-choice.patch: its option names the two.
#
# Usage: mk/build-dolphin.sh TOOLCHAIN_FILE CPU [work dir]
#   TOOLCHAIN_FILE  <Buildroot output>/host/share/buildroot/toolchainfile.cmake
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TOOLCHAIN=${1:?usage: mk/build-dolphin.sh TOOLCHAIN_FILE CPU [work dir]}
CPU=${2:?usage: mk/build-dolphin.sh TOOLCHAIN_FILE CPU [work dir]}
SRC=${3:-/tmp/zyperos-dolphin}
VENDOR=${ZYPEROS_VENDOR:-$ROOT/vendor}
PIN=ef51acdf9160f57da0222c2f9a705b685b5690a5   # libretro/dolphin, ROCKNIX's dolphin-lr pin
FLAGS="-mcpu=$CPU -mno-outline-atomics"

for t in git cmake ninja; do
	command -v $t > /dev/null || { echo "need $t" >&2; exit 1; }
done
[ -f "$TOOLCHAIN" ] || { echo "no toolchain file $TOOLCHAIN" >&2; exit 1; }

mkdir -p "$SRC/tree"
cd "$SRC/tree"
if [ "$(git rev-parse HEAD 2> /dev/null)" != "$PIN" ]; then
	git init -q .
	git fetch -q --depth 1 https://github.com/libretro/dolphin "$PIN"
	git checkout -q FETCH_HEAD
fi
if [ ! -f .dolphin-renderer-choice ]; then
	git apply "$ROOT/mk/patches/dolphin-renderer-choice.patch"
	touch .dolphin-renderer-choice
fi
# Not the ones a libretro build leaves out
git submodule update -q --init --depth 1 --jobs 8 $(git config -f .gitmodules --get-regexp '\.path$' |
	cut -d' ' -f2 | grep -v 'Qt$\|FFmpeg-bin$\|gtest$\|wil$\|libadrenotools$\|cubeb$\|SDL$')

cmake -G Ninja -S . -B "$SRC/build-$CPU" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
	-DCMAKE_BUILD_TYPE=Release -DLIBRETRO=ON -DENABLE_X11=OFF -DENABLE_EGL=ON \
	-DENABLE_VULKAN=ON -DENABLE_HEADLESS=ON -DENABLE_LTO=OFF -DUSE_SYSTEM_LIBS=OFF \
	-DENABLE_GENERIC=OFF -DENABLE_HWDB=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
	-DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS"
cmake --build "$SRC/build-$CPU" --target dolphin_libretro

mkdir -p "$VENDOR/cores-$CPU"
STRIP=$(ls "$(dirname "$TOOLCHAIN")"/../../bin/*-linux-gnu-strip | head -1)
"$STRIP" --strip-unneeded -o "$VENDOR/cores-$CPU/dolphin_libretro.so" \
	"$(find "$SRC/build-$CPU" -name dolphin_libretro.so | head -1)"

# Its Sys folder, without what a libretro build never opens: its windows'
# pictures (Themes), its own pads' profiles and the Wii's lists of names
rm -rf "$VENDOR/dolphin-emu"
mkdir -p "$VENDOR/dolphin-emu"
cp -R Data/Sys "$VENDOR/dolphin-emu/Sys"
rm -rf "$VENDOR/dolphin-emu/Sys/Themes" "$VENDOR/dolphin-emu/Sys/Profiles"
rm -f "$VENDOR/dolphin-emu/Sys/"wiitdb-*.txt
echo "$PIN" > "$VENDOR/dolphin-emu/.pin"
echo "  built  dolphin ($PIN) for $CPU"
# Which patch is in it, for mk/payload.sh to hold it to (mk/core-stamp.sh)
sh "$ROOT/mk/core-stamp.sh" write dolphin "$VENDOR" "$CPU"
