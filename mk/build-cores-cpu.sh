#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build the shelves' cores for one CPU with a Buildroot output's own
# toolchain, with no Docker: for a handheld with a CPU of its own (the Retroid
# Pocket 5's, cortex-a77, the only one built so far). They go in
# vendor/cores-<cpu>/, which mk/vendor-cores.sh puts over vendor/cores/ in
# that handheld's payload alone, so no other handheld's cores change.
#
# The sources are the ones the other scripts here pin: each one's commit and
# sha256 are read from its own script (mk/build-<core>.sh, and the table of
# mk/build-small-cores.sh), and its patches are mk/patches/'s, so a pin or a
# patch changed there changes here too. What differs is the compiler, GCC of
# the system the cores run on in place of Debian's, and its -mcpu; so the
# sha256 of a finished core is not compared with those scripts', which are of
# their own compiler's. Each core is still held to what they hold it to
# before it is installed: no undefined symbol but OpenGL ES's and EGL's, no
# desktop OpenGL, no Vulkan loader linked.
#
# Two are built from nowhere else here:
#   flycast      Dreamcast, NAOMI and Atomiswave on Vulkan or OpenGL ES 3
#                (Flycast's own libretro core), beside flycast2021
#   swanstation  PlayStation on Vulkan or OpenGL ES 3 (libretro's DuckStation),
#                beside PCSX-ReARMed. It needs a BIOS of the console's.
# at the commits ROCKNIX's flycast-lr and swanstation-lr packages pin (read
# 2026-12-29). And mupen64plus_next has paraLLEl-RDP here, the Nintendo 64's
# Vulkan renderer, beside GLideN64 (HAVE_PARALLEL_RDP, ROCKNIX's flags for a
# handheld with Vulkan).
#
# Usage: mk/build-cores-cpu.sh TOOLCHAIN_FILE CPU WORK_DIR [core...]
#   TOOLCHAIN_FILE  <Buildroot output>/host/share/buildroot/toolchainfile.cmake
#   With no core named, every one of them. A core's build folder goes once it
#   is built (KEEP=1 keeps it), and its log stays, WORK_DIR/<core>.log.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TOOLCHAIN=${1:?usage: mk/build-cores-cpu.sh TOOLCHAIN_FILE CPU WORK_DIR [core...]}
CPU=${2:?usage: mk/build-cores-cpu.sh TOOLCHAIN_FILE CPU WORK_DIR [core...]}
WORK=${3:?usage: mk/build-cores-cpu.sh TOOLCHAIN_FILE CPU WORK_DIR [core...]}
shift 3
VENDOR=${ZYPEROS_VENDOR:-$ROOT/vendor}
OUT=$VENDOR/cores-$CPU
JOBS=${JOBS:-$(nproc)}
FLAGS="-mcpu=$CPU -mno-outline-atomics"

[ -f "$TOOLCHAIN" ] || { echo "no toolchain file $TOOLCHAIN" >&2; exit 1; }
HOST=$(cd "$(dirname "$TOOLCHAIN")/../.." && pwd)
GCC=$(ls "$HOST"/bin/*-linux-gnu-gcc | head -1)
X=${GCC%gcc}
for t in git curl cmake ninja patch python3; do
	command -v $t > /dev/null || { echo "need $t" >&2; exit 1; }
done
mkdir -p "$WORK/dl" "$WORK/bin" "$OUT"
WORK=$(cd "$WORK" && pwd)

# What the cores' Makefiles call a compiler and a machine, answered as on the
# handheld: its toolchain, with the CPU's flags, and its uname -m
for t in gcc:gcc g++:g++ cc:gcc c++:g++; do
	printf '#!/bin/sh\nexec "%s%s" "$@" %s\n' "$X" "${t#*:}" "$FLAGS" > "$WORK/bin/${t%%:*}"
done
for t in ar ranlib nm strip ld as objcopy readelf; do
	case $t in ar|ranlib|nm) r=gcc-$t ;; *) r=$t ;; esac
	printf '#!/bin/sh\nexec "%s%s" "$@"\n' "$X" "$r" > "$WORK/bin/$t"
done
printf '#!/bin/sh\nif [ "$1" = -m ] || [ "$1" = -p ]; then echo aarch64; else exec /bin/uname "$@"; fi\n' > "$WORK/bin/uname"
printf '#!/bin/sh\nexec "%s/bin/pkg-config" "$@"\n' "$HOST" > "$WORK/bin/pkg-config"
chmod +x "$WORK"/bin/*

# pinned SCRIPT NAME: the value of NAME= in mk/SCRIPT
pinned() { sed -n "s/^$2=['\"]\{0,1\}\([^ '\"]*\).*/\1/p" "$ROOT/mk/$1" | head -1; }

# tarball REPO COMMIT SHA256: that source in $B/src
tarball() {
	tar=$WORK/dl/${1#*/}-$2.tar.gz
	[ -f "$tar" ] || curl -sSfL --retry 3 -o "$tar.part" "https://github.com/$1/archive/$2.tar.gz"
	[ -f "$tar" ] || mv "$tar.part" "$tar"
	got=$(sha256sum "$tar" | cut -d' ' -f1)
	[ "$got" = "$3" ] || { echo "!! $1 source sha256 $got, expected $3" >&2; exit 1; }
	mkdir -p "$B/src"
	tar -xzf "$tar" -C "$B/src" --strip-components=1
	rm -f "$tar"
}

# tree URL COMMIT [submodule...]: a git tree at a commit, in $B/src, with the
# submodules named (each at the commit the tree records); "all" for every one
tree() {
	url=$1 pin=$2
	shift 2
	mkdir -p "$B/src"
	git -C "$B/src" init -q .
	git -C "$B/src" fetch -q --depth 1 "$url" "$pin"
	git -C "$B/src" -c advice.detachedHead=false checkout -q FETCH_HEAD
	[ $# -gt 0 ] || return 0
	[ "$1" != all ] || shift
	# FreeType's own mirror on GitHub, for a network that has that one alone;
	# the commit is the tree's either way
	git -C "$B/src" -c url.https://github.com/freetype/.insteadOf=https://gitlab.freedesktop.org/freetype/ \
		submodule update -q --init --force --depth 1 --recursive --jobs 8 -- "$@"
}

# patches PREFIX [DIR]: mk/patches/PREFIX*.patch, in name order
patches() {
	for p in "$ROOT/mk/patches/$1"*.patch; do
		[ -f "$p" ] || continue
		patch -s -p1 --forward -d "${2:-$B/src}" < "$p"
	done
}

# as_in SCRIPT PREFIX: the ones of PREFIX that mk/SCRIPT applies, in its order
as_in() {
	for p in $(sed -n "/^ *#/d; s/.*mk\/patches\/\($2[a-z0-9-]*\.patch\)\".*/\1/p" "$ROOT/mk/$1"); do
		patch -s -p1 --forward -d "$B/src" < "$ROOT/mk/patches/$p"
	done
}

mk() { make -j"$JOBS" CC=gcc CXX=g++ AR=ar "$@"; }

# cm SOURCE TARGET ARGS...: a CMake build in $B/b
cm() {
	src=$1 target=$2
	shift 2
	cmake -G Ninja -S "$src" -B "$B/b" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_C_FLAGS="$FLAGS $CM_FLAGS" \
		-DCMAKE_CXX_FLAGS="$FLAGS $CM_FLAGS $CM_CXX" "$@"
	cmake --build "$B/b" -j "$JOBS" --target "$target"
}

# ---- each core: its source, its patches, its build, and SO -----------------

small() {
	line=$(sed -n "/^CORES='/,/^'/p" "$ROOT/mk/build-small-cores.sh" | grep "^$1|")
	IFS='|' read -r _ repo pin sha _ dir args <<-END
		$line
	END
	tarball "$repo" "$pin" "$sha"
	patches "$1-"
	cd "$B/src/$dir"
	# shellcheck disable=SC2086
	mk platform=unix $args
	SO=$B/src/$dir/$1_libretro.so
}

core_mgba() {
	tree https://github.com/libretro/mgba "$(pinned build-mgba-bridge.sh PIN)"
	sed -n '/^FIXES="/,/"$/p' "$ROOT/mk/build-mgba-bridge.sh" | sed 's/^FIXES=//; s/"//g' |
	while IFS=: read -r fix file; do
		git -C "$B/src" fetch -q --depth 2 https://github.com/mgba-emu/mgba "$fix"
		git -C "$B/src" show "$fix" -- "$file" | git -C "$B/src" apply
	done
	CM_FLAGS="-D_FORTIFY_SOURCE=2 -fstack-protector-strong -O2"
	# The system's zlib, as the toolchain has it
	cm "$B/src" mgba_libretro -DBUILD_LIBRETRO=ON -DSKIP_LIBRARY=ON \
		-DUSE_FFMPEG=OFF -DUSE_PNG=OFF -DUSE_LIBZIP=OFF -DUSE_SQLITE3=OFF \
		-DUSE_ELF=OFF -DUSE_EPOXY=OFF -DUSE_DISCORD_RPC=OFF -DUSE_LZMA=OFF -DBUILD_QT=OFF -DBUILD_SDL=OFF
	SO=$B/b/mgba_libretro.so
}

core_flycast2021() {
	s=build-flycast2021.sh
	tarball metallic77/flycast "$(pinned $s PIN)" "$(pinned $s TAR_SHA)"
	patches flycast2021-
	cd "$B/src"
	# GCC 14 stops at a function with no declaration, where Debian's warned:
	# libzip has getpid's and close's header in none of these
	sed -i '1i #include <unistd.h>' core/deps/libzip/mkstemp.c core/deps/libzip/zip_close.c
	mk platform=arm64_cortex_a53_gles2 HAVE_OPENMP=0 GIT_VERSION=603814c
	SO=$B/src/flycast_libretro.so
}

core_mupen64plus_next() {
	s=build-mupen64plus-next.sh
	tarball libretro/mupen64plus-libretro-nx "$(pinned $s PIN)" "$(pinned $s TAR_SHA)"
	patches mupen64plus-next-
	sh "$ROOT/mk/libco-aarch64.sh" install "$B/src/libretro-common/libco/aarch64.c"
	# GCC 13 and newer want the header by its name (ROCKNIX's post_unpack)
	sed -i '/include <string>/a #include <cstdint>' "$B/src/mupen64plus-rsp-paraLLEl/rsp_disasm.cpp" \
		"$B/src/mupen64plus-rsp-paraLLEl/rsp_disasm.hpp"
	cd "$B/src"
	CFLAGS="-DHAVE_UNISTD_H -Wno-error=incompatible-pointer-types" \
		mk platform=arm64_cortex_a53_gles3 HAVE_PARALLEL_RSP=1 HAVE_PARALLEL_RDP=1 GIT_VERSION=" f275caf"
	SO=$B/src/mupen64plus_next_libretro.so
}

core_parallel_n64() {
	s=build-parallel-n64.sh
	tarball libretro/parallel-n64 "$(pinned $s PIN)" "$(pinned $s TAR_SHA)"
	as_in $s parallel-n64-
	sh "$ROOT/mk/libco-aarch64.sh" install "$B/src/libretro-common/libco/aarch64.c"
	cd "$B/src"
	# CFLAGS from the environment: on make's command line they would replace the
	# Makefile's own, its include folders with them
	CFLAGS="-std=gnu17 -Wno-incompatible-pointer-types" mk platform=unix-gles GIT_VERSION=" 334998e" \
		CPUFLAGS="-DNO_ASM -DARM -DARM_ASM -DDONT_WANT_ARM_OPTIMIZATIONS -DARM_FIX -DCLASSIC -DARM64 -march=armv8-a+crc"
	SO=$B/src/parallel_n64_libretro.so
}

core_pcsx_rearmed() {
	s=build-pcsx-rearmed.sh
	tarball libretro/pcsx_rearmed "$(pinned $s PIN)" "$(pinned $s TAR_SHA)"
	patches pcsx_rearmed-
	d=$(pinned $s DESCRIBE)
	printf '#!/bin/sh\ncase "$*" in "describe --always") echo %s ;; "rev-parse --short HEAD") echo %s ;; *) exit 1 ;; esac\n' \
		"$d" "${d##*-g}" > "$B/git"
	chmod +x "$B/git"
	cd "$B/src"
	PATH=$B:$PATH mk -f Makefile.libretro platform=unix SOURCE_DATE_EPOCH="$(pinned $s EPOCH)"
	SO=$B/src/pcsx_rearmed_libretro.so
}

core_ppsspp() {
	s=build-ppsspp.sh
	# shellcheck disable=SC2046
	tree https://github.com/hrydgard/ppsspp "$(pinned $s PIN)" \
		$(sed -n "/^SUBMODULES='/,/'$/p" "$ROOT/mk/$s" | sed "s/^SUBMODULES=//; s/'//g")
	# In the order build-ppsspp.sh applies them
	sed -n 's/.*mk\/patches\/\(ppsspp-[a-z0-9-]*\.patch\)".*/\1/p' "$ROOT/mk/$s" | while read -r p; do
		git -C "$B/src" apply "$ROOT/mk/patches/$p"
	done
	export SOURCE_DATE_EPOCH; SOURCE_DATE_EPOCH=$(pinned $s EPOCH)
	CM_FLAGS="-Ofast -fno-tree-slp-vectorize"
	cm "$B/src" ppsspp_libretro -DLIBRETRO=ON -DFORCED_CPU=aarch64 -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
		-DUSING_GLES2=ON -DUSING_FBDEV=ON -DUSING_EGL=OFF \
		-DVULKAN=ON -DUSE_VULKAN_DISPLAY_KHR=ON -DUSING_X11_VULKAN=OFF -DUSE_WAYLAND_WSI=OFF \
		-DUSE_FFMPEG=ON -DUSE_SYSTEM_FFMPEG=OFF -DBUILD_SHARED_LIBS=OFF \
		-DANDROID=OFF -DWIN32=OFF -DAPPLE=OFF -DUSING_QT_UI=OFF -DUNITTEST=OFF \
		-DSIMULATOR=OFF -DHEADLESS=OFF -DUSE_DISCORD=OFF -DUSE_MINIUPNPC=OFF
	python3 "$ROOT/mk/ppsspp-copy-check.py" "$B/b"
	SO=$(find "$B/b" -name ppsspp_libretro.so | head -1)
	rm -rf "$VENDOR/ppsspp"
	mkdir -p "$VENDOR/ppsspp"
	( cd "$B/src/assets" && find . -type f ! -name .git | while IFS= read -r f; do
		mkdir -p "$VENDOR/ppsspp/${f%/*}"; cp "$f" "$VENDOR/ppsspp/$f"; done )
	pinned $s PIN > "$VENDOR/ppsspp/.pin"
}

core_scummvm() {
	s=build-scummvm.sh
	tarball scummvm/scummvm "$(pinned $s PIN)" "$(pinned $s TAR_SHA)"
	D=$B/src/backends/platform/libretro/deps
	mv "$B/src" "$B/keep"
	tarball libretro/libretro-deps "$(pinned $s DEPS_PIN)" "$(pinned $s DEPS_SHA)"
	mv "$B/src" "$B/libretro-deps"
	tarball libretro/libretro-common "$(pinned $s COMMON_PIN)" "$(pinned $s COMMON_SHA)"
	mv "$B/src" "$B/libretro-common"
	mv "$B/keep" "$B/src"
	mkdir -p "$D"
	mv "$B/libretro-deps" "$B/libretro-common" "$D/"
	sh "$ROOT/mk/libco-aarch64.sh" install "$D/libretro-common/libco/aarch64.c"
	cd "$B/src/backends/platform/libretro"
	# Its rules call $(AR) with the archive alone, the flags in the variable
	mk platform=unix FORCE_OPENGLNONE=1 DEPS_SUBMODULES= AR='ar cru'
	mk platform=unix FORCE_OPENGLNONE=1 DEPS_SUBMODULES= datafiles
	rm -rf "$VENDOR/scummvm" "$B/data"
	mkdir -p "$B/data"
	python3 -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' scummvm.zip "$B/data"
	mv "$B/data/scummvm" "$VENDOR/scummvm"
	pinned $s PIN > "$VENDOR/scummvm/.pin"
	SO=$B/src/backends/platform/libretro/scummvm_libretro.so
}

core_tic80() {
	s=build-tic80.sh
	# shellcheck disable=SC2046
	tree https://github.com/nesbox/TIC-80 "$(pinned $s PIN)" \
		$(sed -n "/^SUBMODULES='/,/'$/p" "$ROOT/mk/$s" | sed "s/^SUBMODULES=//; s/'//g")
	patches tic80-
	export SOURCE_DATE_EPOCH; SOURCE_DATE_EPOCH=$(pinned $s EPOCH)
	# Janet writes its own source with a program it builds and runs first: with
	# this computer's compiler. CMake has the same command, and finds it done
	PATH=${PATH#*:} make -C "$B/src/vendor/janet" build/c/janet.c CC=/usr/bin/cc
	cm "$B/src" tic80_libretro -DBUILD_LIBRETRO=ON \
		-DBUILD_PLAYER=OFF -DBUILD_SDL=OFF -DBUILD_SDLGPU=OFF -DBUILD_SOKOL=OFF \
		-DBUILD_EDITORS=OFF -DBUILD_SURF=OFF -DBUILD_TOOLS=OFF -DBUILD_PRO=OFF \
		-DBUILD_DEMO_CARTS=OFF -DBUILD_STATIC=ON -DBUILD_TOUCH_INPUT=OFF \
		-DBUILD_WITH_ALL=ON -DBUILD_WITH_RUBY=OFF -DBUILD_WITH_FORTH=OFF \
		-DBUILD_WITH_GRAVITY=OFF -DBUILD_WITH_MINISCRIPT=OFF -DBUILD_WITH_ZLIB=ON
	SO=$(find "$B/b" "$B/src" -name tic80_libretro.so | head -1)
}

core_fake08() {
	tree https://github.com/jtothebell/fake-08 "$(pinned build-fake08.sh PIN)" all
	as_in build-fake08.sh fake08-
	cd "$B/src/platform/libretro"
	H="-D_FORTIFY_SOURCE=2 -fstack-protector-strong"
	CFLAGS=$H CXXFLAGS=$H make -j"$JOBS" platform=unix
	SO=$B/src/platform/libretro/fake08_libretro.so
}

saturn() {   # NAME REPO SCRIPT
	tarball "$2" "$(pinned "$3" PIN)" "$(pinned "$3" TAR_SHA)"
	as_in "$3" yabasanshiro-
	cd "$B/src/yabause/src/libretro"
	sed -i 's/-O[23]/-Ofast -ffast-math/' Makefile
	# -Wno-error: it calls one function of its own with no declaration, which
	# returns nothing
	CFLAGS="$THREADS -flto=auto -fipa-pta -std=gnu17 -Wno-incompatible-pointer-types -Wno-error=implicit-function-declaration" CXXFLAGS="$THREADS -flto=auto -fipa-pta" LDFLAGS="-flto=auto -fipa-pta" \
		make -j"$JOBS" platform=arm64_cortex_a53_gles3 "GIT_VERSION=\" $(pinned "$3" PIN | cut -c1-7)\""
	SO=$B/src/yabause/src/libretro/$1_libretro.so
}
core_yabasanshiro()         { THREADS=-DYAB_ASYNC_RENDERING; saturn yabasanshiro libretro/yabause build-yabasanshiro.sh; }
core_yabasanshiro_beehive() { THREADS=; saturn yabasanshiro_beehive moroboshi69/yabasanshiro-beehive build-yabasanshiro-beehive.sh; }

core_flycast() {
	tree https://github.com/flyinghead/flycast 7adbf3caef251b153e348df3f469a0f35878339d all
	patches flycast-
	cm "$B/src" flycast_libretro -DLIBRETRO=ON -DUSE_OPENGL=ON -DUSE_GLES=ON -DUSE_VULKAN=ON \
		-DWITH_SYSTEM_ZLIB=ON -DUSE_OPENMP=OFF
	SO=$(find "$B/b" -name 'flycast_libretro.so' | head -1)
}

core_swanstation() {
	tarball libretro/swanstation 631f0fb31b809e0f889d7c551fe695788e39c1d3 \
		a7da357d6eea94b5b88c0cbb8d6d55980d027af34eac96fcd88496ec11202852
	patches swanstation-
	cm "$B/src" swanstation_libretro -DBUILD_LIBRETRO_CORE=ON
	SO=$(find "$B/b" -name 'swanstation_libretro.so' | head -1)
}

# The DS's, by its own build.sh and no other compiler than its own: the
# profile DSperate commits is GCC 13.3's of Ubuntu 24.04, and applies to that
# one alone. So this machine must have it (g++-aarch64-linux-gnu and
# libvulkan-dev, the packages of dsperate-lr's Dockerfile), and the core is
# untuned, as mk/build-dsperate.sh's is. Built where that one is, in /w: the
# profile names each object by its path.
core_dsperate() {
	s=build-dsperate.sh
	[ "$(aarch64-linux-gnu-gcc -dumpfullversion)" = 13.3.0 ] || { echo "need Ubuntu 24.04's aarch64-linux-gnu-gcc 13.3"; exit 1; }
	if [ -e /w ]; then   # an earlier build's, and no other's
		[ "$(git -C /w remote get-url origin)" = https://github.com/thwonp/dsperate-lr.git ] ||
			{ echo "/w is something else's: DSperate is built in it"; exit 1; }
		git -C /w submodule -q foreach 'git reset -q --hard; git clean -q -fd'
	else
		git clone -q https://github.com/thwonp/dsperate-lr.git /w
	fi
	cd /w
	git checkout -q -f "$(pinned $s LR)"
	git clean -q -fd -e /build
	git submodule -q update --init --force
	git -C DSperate fetch -q origin refs/tags/v3.4.1:refs/tags/v3.4.1
	git -C DSperate checkout -q -f "$(pinned $s DS)"
	sed -n 's/^git -C "$SRC" apply "$ROOT\/mk\/patches\/\(.*\)"$/\1/p' "$ROOT/mk/$s" | while read -r p; do
		git apply "$ROOT/mk/patches/$p"
	done
	DSPERATE_TUNE='' PATH=${PATH#*:} ./build.sh /w/build
	cd "$B"
	cp /w/build/dsperate_libretro.so "$B/"
	echo "/w is left there, for whoever ran this to take out"
	SO=$B/dsperate_libretro.so
}

# get NAME URL SHA256: a file in $WORK/dl, checked
get() {
	[ -f "$WORK/dl/$1" ] || curl -sSfL --retry 4 -o "$WORK/dl/$1" "$2"
	echo "$3  $WORK/dl/$1" | sha256sum -c --quiet
}

# Java ME's: the core, its app and the Java runtime it starts, as
# mk/build-freej2me.sh makes them, the app and the runtime with this machine's
# JDK. A jlink runs for another machine's runtime only at that runtime's own
# version, 21.0.13. Ant from Maven's two jars of the same release.
core_freej2me_plus() {
	s=build-freej2me.sh
	pin=$(pinned $s PIN)
	tarball TASEmulators/freej2me-plus "$pin" "$(pinned $s TAR_SHA)"
	as_in $s freej2me-plus-
	jdk=$(pinned $s JDK)
	get "$jdk" "https://github.com/adoptium/temurin21-binaries/releases/download/jdk-21.0.13%2B9/$jdk" "$(pinned $s JDK_SHA)"
	get dejavu.tar.bz2 https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2 \
		"$(pinned $s DEJAVU_SHA)"
	m=https://repo1.maven.org/maven2/org/apache/ant
	get ant.jar $m/ant/1.10.15/ant-1.10.15.jar 763acda4a69588c9ea8817a952851ff0c2fc4bffa1d081c2565dc407f29d5794
	get ant-launcher.jar $m/ant-launcher/1.10.15/ant-launcher-1.10.15.jar \
		5c8551990307a032336d98ddaed549a39a689f07d4d4c6b950601bf22b3d6a1b
	cd "$B/src"
	mk -C src/libretro platform=unix
	SO=$B/src/src/libretro/freej2me_plus_libretro.so
	mkdir "$B/jdk" "$B/fonts" "$B/rt"
	tar -xzf "$WORK/dl/$jdk" -C "$B/jdk" --strip-components=1
	# That JDK's jlink runs on the handheld alone: this computer's Java 21 puts
	# the same modules together (--module-path is that JDK's)
	printf '#!/bin/sh\nexec "%s" "$@"\n' "$(command -v jlink)" > "$B/jdk/bin/jlink"
	java -cp "$WORK/dl/ant.jar:$WORK/dl/ant-launcher.jar" org.apache.tools.ant.launch.Launcher -noinput build-runtime \
		-Dsource.version=8 -Dtarget.version=8 -Dplatform=linux-arm64 -Druntime.jdk.home="$B/jdk"
	rt=$B/src/build/freej2me_plus_runtime_linux-arm64.tar.gz
	tar -xzf "$rt" -C "$B/rt"
	R=$B/rt/freej2me_plus_runtime/linux-arm64
	mkdir -p "$R/lib/fonts"
	tar -xjf "$WORK/dl/dejavu.tar.bz2" -C "$R/lib/fonts" --strip-components=2 dejavu-fonts-ttf-2.37/ttf/DejaVuSans.ttf
	tar -xjOf "$WORK/dl/dejavu.tar.bz2" dejavu-fonts-ttf-2.37/LICENSE > "$R/lib/fonts/LICENSE-DejaVu"
	printf '%s\n' '# FreeJ2ME-Plus on plastron, which has no fontconfig (mk/build-freej2me.sh)' \
		'version=1' 'allfonts.latin-1=DejaVu Sans' 'sequence.allfonts=latin-1' \
		'filename.DejaVu_Sans=$JRE_LIB_FONTS/DejaVuSans.ttf' > "$R/lib/fontconfig.properties"
	# Bios/ is exFAT, which holds no link, and the core's tar stops at the first
	[ -z "$(find "$B/rt" -type l)" ]
	tar -C "$B/rt" --sort=name --owner=0 --group=0 --numeric-owner -cf - freej2me_plus_runtime | gzip -n > "$rt"
	mkdir -p "$VENDOR/freej2me"
	cp "$B/src/build/freej2me_plus-lr.jar" "$rt" "$VENDOR/freej2me/"
	# What launch.sh compares to copy the two to Bios/ again
	printf '%s %s %s\n' "$pin" "$(sha256sum < "$B/src/build/freej2me_plus-lr.jar" | cut -d' ' -f1)" \
		"$(sha256sum < "$rt" | cut -d' ' -f1)" > "$VENDOR/freej2me/.pin"
}

# OpenBOR, a program and no core: vendor/openbor/. libvpx, which the system
# has not, is built static into it.
core_openbor() {
	s=build-openbor.sh
	tarball webmproject/libvpx 1024874c5919305883187e2953de8fcb4c3d7fa6 274c00c0b21f03a9152e324b1989f73b74268aa8545b39ef5faccc50fdb56393
	mv "$B/src" "$B/vpx"
	mkdir -p "$B/vpx/b" "$B/lib"
	( cd "$B/vpx/b" && CROSS=$X LD=${X}gcc ../configure --target=arm64-linux-gcc --disable-examples \
		--disable-tools --disable-docs --disable-unit-tests --disable-vp8-encoder --disable-vp9-encoder \
		--enable-static --disable-shared --enable-pic --extra-cflags="$FLAGS" && make -j"$JOBS" libvpx.a )
	cp "$B/vpx/b/libvpx.a" "$B/lib/"
	pin=$(pinned $s PIN)
	tarball DCurrent/openbor "$pin" "$(pinned $s TAR_SHA)"
	cd "$B/src/engine"
	sed -i 's|-Werror||g' Makefile
	printf '%s\n%s\n' "$(pinned $s BUILD_NO)" "$(echo "$pin" | cut -c1-7)" | LC_ALL=C bash version.sh
	r=$("${X}gcc" -print-sysroot)
	export SOURCE_DATE_EPOCH; SOURCE_DATE_EPOCH=$(pinned $s SOURCE_DATE_EPOCH | cut -d' ' -f1)
	p=${X##*/}
	# OpenBOR's C has calls with no declaration, a warning until GCC 14
	PATH=$HOST/bin:$PATH make -j"$JOBS" BUILD_LINUX_LE_arm=1 SDKPATH="$r" LNXDEV="$HOST/bin" PREFIX="$p" \
		CC="${X}gcc $FLAGS -std=gnu99 -fpermissive -I$r/usr/include/libpng16 -I$B/vpx -L$B/lib"
	for lib in $("${X}readelf" -d OpenBOR | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p'); do
		case $lib in
		libSDL2-2.0.so.0|libpng16.so.16|libz.so.1|libogg.so.0|libvorbis.so.0|libvorbisfile.so.3|libm.so.6|libpthread.so.0|libc.so.6|ld-linux-aarch64.so.1) ;;
		*) echo "!! OpenBOR needs $lib, which the system has not"; exit 1 ;;
		esac
	done
	mkdir -p "$VENDOR/openbor"
	cp OpenBOR "$B/src/LICENSE" "$VENDOR/openbor/"
	cp "$B/vpx/LICENSE" "$VENDOR/openbor/LICENSE.libvpx"
	DONE=1
}

SMALL='genesis_plus_gx mednafen_vb vecx gearcoleco gambatte prboom snes9x gpsp mednafen_supergrafx
snes9x_beehive genesis_plus_gx_beehive mednafen_supergrafx_beehive'
BIG='mgba flycast2021 mupen64plus_next parallel_n64 pcsx_rearmed ppsspp scummvm tic80 fake08
yabasanshiro yabasanshiro_beehive flycast swanstation dsperate freej2me_plus openbor'
# The ones with patches of ours, which mk/core-stamp.sh stamps
stamped() { sh "$ROOT/mk/core-stamp.sh" list | awk '{print $1}' | grep -qx "$1"; }

one() {   # in a shell of its own, its output the core's log
	set -ex
	B=$WORK/$1 SO= DONE= CM_FLAGS= CM_CXX=
	PATH=$WORK/bin:$PATH
	rm -rf "$B"
	mkdir -p "$B"
	case " $(echo $SMALL) " in *" $1 "*) small "$1" ;; *) "core_$1" ;; esac
	if [ -n "$DONE" ]; then [ -n "$KEEP" ] || rm -rf "$B"; exit 0; fi
	[ -f "$SO" ]
	"${X}strip" --strip-unneeded "$SO"
	left=$("${X}nm" -D -u "$SO" | grep -v ' w ' | grep -v '@' | grep -v ' e\{0,1\}gl[A-Z]' || true)
	# zlib's own are unversioned where a core links the system's
	if "${X}readelf" -d "$SO" | grep -q 'libz\.so'; then
		left=$(echo "$left" | grep -Ev ' (adler32|crc32|deflate|inflate|gz|compress|uncompress|zError|zlibVersion)' || true)
	fi
	[ -z "$left" ] || { echo "!! undefined symbols, it would not dlopen: $left"; exit 1; }
	! "${X}readelf" -d "$SO" | grep -E 'NEEDED.*(libGL\.|libvulkan)' || { echo "!! links what the system has not"; exit 1; }
	cp "$SO" "$OUT/$1_libretro.so"
	if stamped "$1"; then
		sh "$ROOT/mk/core-stamp.sh" write "$1" "$VENDOR" "$CPU"
		sh "$ROOT/mk/core-stamp.sh" pin "$1" "cores-$CPU" "$VENDOR"
	fi
	[ -n "$KEEP" ] || rm -rf "$B"
}

[ $# -gt 0 ] || set -- $SMALL $BIG
bad=
for c; do
	# Not `if ( one )`: a shell run as a condition ignores its own set -e, and
	# a build that failed went on to say it was built
	rm -f "$OUT/${c}_libretro.so"
	set +e
	( one "$c" ) > "$WORK/$c.log" 2>&1
	r=$?
	set -e
	if [ $r = 0 ]; then echo "  built  $c"
	else echo "  FAILED $c ($WORK/$c.log)"; bad="$bad $c"; fi
done
[ -z "$bad" ] || exit 1
