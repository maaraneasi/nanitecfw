# FiiO Echo Nano custom firmware: patches the official V3.0.0 image you supply.
#
#   make                           build out/NANOV300.IMG from NANOV300.IMG (stock) + patches/ + src/
#   make FW=path/to/NANOV300.IMG   stock image somewhere else
#   make DATE=20261205             build date (default 20261201, one day after stock V3.0.0)
#   make UILANG=pt                 force the UI language at every boot (en, pt, es, fr, de, ...)
#   make MINIMAL=1                 minimal mode (minimal/*.patch, *.S); so far: Flip screen (aka Auto Rotate) on, artist order, double press = previous/next artist
#   make GAPLOG=1                  gapless diagnostics: write CFWGAP.TXT (make clean first when switching)
#   make recovery                  unmodified stock code dated 20261202 -> out/recovery/NANOV300.IMG
#   make check                     is the input the expected stock image?
#   make info / verify / diff / clean

FW       ?= NANOV300.IMG
OUT      ?= out/NANOV300.IMG
DATE     ?= 20261201
PY       := python3
FWTOOL   := $(PY) tools/rknano_fw.py

MINIMAL  ?=

MINIMAL_EXCLUDE_STEMS := \
	gapless_menu gapless_menu_10_mod32_cave gapless_menu_11_mod32_get gapless_menu_12_mod32_set \
	library_menu library_menu_40_mod22_dispatch library_menu_41_mod22_route \
	library_menu_42_mod22_restore library_menu_43_mod22_restore_call library_menu_44_mod22_route \
	recent_albums_menu \
	shuffle_menu shuffle_10_mod21_cave shuffle_11_mod21_route shuffle_12_mod21_strip \
	shuffle_13_mod21_strip shuffle_20_mod23_key shuffle_21_mod23_call

ALL_PATCHES := $(sort $(wildcard patches/*.patch))
ALL_ASM     := $(sort $(wildcard patches/*.S))

ifeq ($(filter 1,$(MINIMAL)),)
PATCHES := $(ALL_PATCHES)
ASM     := $(ALL_ASM)
else
PATCHES := $(filter-out $(addprefix patches/,$(addsuffix .patch,$(MINIMAL_EXCLUDE_STEMS))),$(ALL_PATCHES))
ASM     := $(filter-out $(addprefix patches/,$(addsuffix .S,$(MINIMAL_EXCLUDE_STEMS))),$(ALL_ASM))
endif

GEN      := $(ASM:patches/%.S=out/gen/%.patch)
SRC      := $(wildcard src/*.c src/*.S src/*.h src/*.ld)
BLOB     := out/gen/cfw_blob.patch out/gen/cfw_hooks.patch
PLAYSRC  := $(wildcard play/*.c play/*.S play/*.h play/*.ld) src/fw.h src/libc.c
PLAY     := out/gen/play_blob.patch out/gen/play_hooks.patch
GAPLOG   ?= 0
UILANG   ?=
MINASM   := $(sort $(wildcard minimal/*.S))
MINGEN   := $(MINASM:minimal/%.S=out/gen/min_%.patch)
MINPATCH := $(if $(filter 1,$(MINIMAL)),$(sort $(wildcard minimal/*.patch)) $(MINGEN))
LANGGEN  := $(if $(UILANG),out/gen/ui_lang.patch)

ifeq ($(filter grouped-target,$(.FEATURES)),)
$(error GNU make 4.3 or newer needed (on macOS: brew install make, then run gmake))
endif
ifeq ($(shell command -v arm-none-eabi-gcc),)
$(warning arm-none-eabi-gcc not found - see README "Build")
endif

.PHONY: all build recovery check verify info diff help clean

all: build

help:
	@sed -n 's/^#   //p' Makefile

check:
	$(FWTOOL) check $(FW)

build: check $(GEN) $(BLOB) $(PLAY) $(LANGGEN) $(MINPATCH)
	@mkdir -p $(dir $(OUT))
	$(FWTOOL) patch $(FW) $(OUT) --date $(DATE) $(addprefix @,$(PATCHES) $(GEN) $(BLOB) $(PLAY) $(LANGGEN) $(MINPATCH))
	$(FWTOOL) crc $(OUT)

# C code run from RAM during the library refresh; syms.inc exports its symbols to patches/*.S
$(BLOB) out/gen/syms.inc &: $(SRC) src/hooks.txt tools/build_blob.sh tools/hooks.py
	tools/build_blob.sh out/gen $(FW)

# resident playback module (gapless), firmware module 35; play_syms.inc for patches/*.S
$(PLAY) out/gen/play_syms.inc &: $(PLAYSRC) play/hooks.txt tools/build_play.sh tools/hooks.py
	GAPLOG=$(GAPLOG) tools/build_play.sh out/gen $(FW)

# regenerated on every build, so that a changed UILANG takes effect
.PHONY: FORCE
out/gen/ui_lang.patch: FORCE
	@mkdir -p $(dir $@)
	$(PY) tools/lang_patch.py $(UILANG) $@

# stock code, new date: the loader boots the newest valid copy, so the original
# image would not replace a newer custom build
ifeq ($(origin DATE),file)
recovery: DATE := 20261202
endif
recovery: check
	@mkdir -p out/recovery
	$(FWTOOL) patch $(FW) out/recovery/NANOV300.IMG --date $(DATE)
	$(FWTOOL) crc out/recovery/NANOV300.IMG

out/gen/min_%.patch: minimal/%.S patches/fw.inc out/gen/play_syms.inc tools/asm2patch.sh
	tools/asm2patch.sh $< $@

out/gen/%.patch: patches/%.S patches/fw.inc out/gen/syms.inc out/gen/play_syms.inc tools/asm2patch.sh
	tools/asm2patch.sh $< $@

verify:
	$(FWTOOL) crc $(OUT)

info:
	$(FWTOOL) info $(FW)

# byte ranges that differ from stock
diff:
	@cmp -l $(FW) $(OUT) | awk 'NR==1||$$1!=p+1{if(NR>1)printf "-0x%x\n",p-1;printf "0x%x",$$1-1}{p=$$1}END{if(NR)printf "-0x%x\n",p-1}'

clean:
	rm -rf out
