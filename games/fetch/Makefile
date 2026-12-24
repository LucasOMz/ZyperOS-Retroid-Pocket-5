# SPDX-License-Identifier: GPL-3.0-only
# Fetch, for the Super Nintendo: build/Fetch.sfc.
#
#   make            the ROM (fetches PVSnesLib the first time: tools.sh)
#   make clean
PVSNESLIB_HOME ?= $(shell sh tools.sh)
FETCH_PYTHON ?= python3
T := $(PVSNESLIB_HOME)
B := $(T)/devkitsnes/bin
CFLAGS := -I$(T)/pvsneslib/include -I$(T)/devkitsnes/include -I.
LIB := $(T)/pvsneslib/lib/LoROM_FastROM
OBJ := build/main.obj build/engine.obj build/art_data.obj

.DELETE_ON_ERROR:
all: build/Fetch.sfc

art_data.asm art.h: art.py
	PYTHONDONTWRITEBYTECODE=1 $(FETCH_PYTHON) art.py gen

build/hdr.asm: hdr.asm
	@mkdir -p build
	cp hdr.asm $@

build/main.ps: src/main.c src/engine.h art.h build/hdr.asm
	$(B)/816-tcc $(CFLAGS) -Wall -c src/main.c -F -o $@
build/main.asm: build/main.ps
	$(T)/devkitsnes/tools/816-opt -q -i $< -o build/main.asp
	$(T)/devkitsnes/tools/constify src/main.c build/main.asp $@
build/main.obj: build/main.asm
	$(B)/wla-65816 -d -s -x -I build -o $@ $<
build/engine.obj: src/engine.asm build/hdr.asm
	$(B)/wla-65816 -d -s -x -I build -o $@ $<
build/art_data.obj: art_data.asm build/hdr.asm
	$(B)/wla-65816 -d -s -x -I build -o $@ $<
build/Fetch.sfc: $(OBJ)
	printf '[objects]\n' > build/link
	printf '%s\n' $(OBJ) $(LIB)/*.obj >> build/link
	$(B)/wlalink -d -s -A -c -L $(LIB) build/link $@

# The ROM in a libretro core, without a window: test/play.c
build/play: test/play.c
	@mkdir -p build
	$(CC) -O2 -Wall -o $@ $< $(if $(filter Linux,$(shell uname)),-ldl)

clean:
	rm -rf build gen art_data.asm art.h
.PHONY: all clean
