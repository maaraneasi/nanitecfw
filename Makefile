# FiiO Echo Nano custom firmware: patches the official V3.0.0 image you supply.
#
#   make                 build out/NANOV300.IMG from NANOV300.IMG (stock) + patches/ + src/
#   make FW=path/to/NANOV300.IMG   stock image somewhere else
#   make DATE=20261205   build date (default 20261201, one day after stock V3.0.0)
#   make GAPLOG=1        gapless diagnostics: write CFWGAP.TXT (make clean first when switching)
#   make recovery        unmodified stock code dated 20261202 -> out/recovery/NANOV300.IMG
#   make check           is the input the expected stock image?
#   make info / verify / diff / clean

FW      ?= NANOV300.IMG
OUT     ?= out/NANOV300.IMG
DATE    ?= 20261201
PY      := python3
FWTOOL  := $(PY) tools/rknano_fw.py

PATCHES := $(sort $(wildcard patches/*.patch))
ASM     := $(sort $(wildcard patches/*.S))
GEN     := $(ASM:patches/%.S=out/gen/%.patch)
SRC     := $(wildcard src/*.c src/*.S src/*.h src/*.ld)
BLOB    := out/gen/cfw_blob.patch out/gen/cfw_hooks.patch
PLAYSRC := $(wildcard play/*.c play/*.S play/*.h play/*.ld) src/fw.h src/libc.c
PLAY    := out/gen/play_blob.patch out/gen/play_hooks.patch
GAPLOG  ?= 0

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

build: check $(GEN) $(BLOB) $(PLAY)
	@mkdir -p $(dir $(OUT))
	$(FWTOOL) patch $(FW) $(OUT) --date $(DATE) $(addprefix @,$(PATCHES) $(GEN) $(BLOB) $(PLAY))
	$(FWTOOL) crc $(OUT)

# C code run from RAM during the library refresh; syms.inc exports its symbols to patches/*.S
$(BLOB) out/gen/syms.inc &: $(SRC) src/hooks.txt tools/build_blob.sh tools/hooks.py
	tools/build_blob.sh out/gen $(FW)

# resident playback module (gapless), firmware module 35; play_syms.inc for patches/*.S
$(PLAY) out/gen/play_syms.inc &: $(PLAYSRC) play/hooks.txt tools/build_play.sh tools/hooks.py
	GAPLOG=$(GAPLOG) tools/build_play.sh out/gen $(FW)

# stock code, new date: the loader boots the newest valid copy, so the original
# image would not replace a newer custom build
ifeq ($(origin DATE),file)
recovery: DATE := 20261202
endif
recovery: check
	@mkdir -p out/recovery
	$(FWTOOL) patch $(FW) out/recovery/NANOV300.IMG --date $(DATE)
	$(FWTOOL) crc out/recovery/NANOV300.IMG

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
