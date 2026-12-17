# ==============================================================================
#  EZ-Flash Junior 1.06 Chinese Color Custom Kernel Pro (ezgb-mod-zhcolor-pro)
#  Toolchain: GBDK-2020 4.5.0 (SDCC 4.5.1, Sharp SM83 target)
#
#  Quick Build:
#    export GBDK_HOME=/path/to/gbdk
#    make              # builds release/zh/ezgb.dat (1 MB / 64 MBC5 ROM Banks)
#    make clean        # removes intermediate build artifacts
# ==============================================================================

ifneq ($(strip $(GBDK_HOME)),)
  GBDK := $(GBDK_HOME)
else ifneq ($(strip $(GBDK)),)
  GBDK := $(GBDK)
else ifneq ($(wildcard ../../tools/gbdk-2020-4.5.0/gbdk/bin/lcc),)
  GBDK := ../../tools/gbdk-2020-4.5.0/gbdk
else ifneq ($(wildcard $(HOME)/gbdk/bin/lcc),)
  GBDK := $(HOME)/gbdk
else ifneq ($(wildcard $(HOME)/tools/gbdk/bin/lcc),)
  GBDK := $(HOME)/tools/gbdk
else ifneq ($(wildcard /opt/gbdk/bin/lcc),)
  GBDK := /opt/gbdk
else ifneq ($(shell command -v lcc 2>/dev/null),)
  GBDK := $(patsubst %/bin/lcc,%,$(shell command -v lcc 2>/dev/null))
else
  GBDK := /opt/gbdk
endif

LCC   := $(GBDK)/bin/lcc
REL   := release

# Default to the 64-Bank (1 MB) Chinese Color Pro build
LANG  ?= zh

ifeq ($(LANG),zh)
  BUILD    := build/zh
  PROG     := ezgb_zh
  RELDIR   := $(REL)/zh
  ROMBANKS := -Wm-yo64
  MBCTYPE  := -Wm-yt0x19
  LANGDEF  := -DLANG_ZH
  CGBFLAG  := -Wm-yc
  LANG_SRCS := ui_zh_home ui_zh ui_zh_ext ui_zh_scroll ui_zh_fast asc12x6 s4_assets list_zh s4_pages s6_tabs fav search_zh cheat_zh cheat_patch cheat_patch_gg cheat_cache wavplay_hdr wavplay_viz wavplay_cas wavplay_cas_hub12 wavplay_cas_or12 midplay midplay_synth vgmplay theme_wp wp_data0 wp_data1 v8_hub_wp ml_fold v9_plus
  LANG_SRCS += hzk12_0 hzk12_1 hzk12_2 hzk12_3 hzk12_4 hzk12_5 \
               hzk12_6 hzk12_7 hzk12_8 hzk12_9 hzk12_10 hzk12_11
  LANG_SRCS += cp936_0 cp936_1 cp936_2 cp936_3 cp936_4 cp936_5 cp936_6 cp936_7
  LANG_SRCS += hzk10_0 hzk10_1 hzk10_2 hzk10_3 hzk10_4 hzk10_5 hzk10_6 hzk10_7
else
  BUILD    := build
  PROG     := ezgb
  RELDIR   := $(REL)/en
  ROMBANKS := -Wm-yo16
  MBCTYPE  := -Wm-yt0x01
  CGBFLAG  :=
  LANGDEF  :=
  LANG_SRCS := fill_fast font12 font12_data list12
endif

DEBUG ?= 0
ifneq ($(DEBUG),0)
  BUILD    := $(patsubst build%,build/debug%,$(BUILD))
  DEBUGDEF := -DMOD_DEBUG
  DEBUGVAL := 1
  RELNAME  := ezgb-debug.dat
else
  DEBUGDEF :=
  DEBUGVAL := 0
  RELNAME  := ezgb.dat
endif
ROMCHECK ?= $(DEBUGVAL)

SRCS := main ezgb_hw diskio ff ff_1 ff_2 ff_3 ff_4 ffunicode \
        SD_operate GBcard_OP RTC Help UI Bank_fun
SRCS += drawing vram_put browser ezcfg launch sgb list8 setpage rommenu modmisc sdlist savemgr ff_5 plays textview msgbox
SRCS += $(LANG_SRCS)

OBJS   := $(addprefix $(BUILD)/,$(addsuffix .o,$(SRCS)))
TARGET := $(BUILD)/$(PROG).dat
RELDAT := $(RELDIR)/$(RELNAME)

CFLAGS  := -Isource -I$(BUILD) -Wf--include=port_types.h $(LANGDEF) $(DEBUGDEF) $(EXTRA_DEFS)
LDFLAGS := $(ROMBANKS) $(CGBFLAG) $(MBCTYPE) -Wm-ys -Wm-yn"EZGB" -Wl-b_CODE=0x600

all: checktoolchain checktext $(RELDAT)

checktoolchain:
	@test -x "$(LCC)" || { echo "[ERROR] GBDK-2020 lcc not found at $(LCC). Set GBDK_HOME=/path/to/gbdk (GBDK-2020 4.5.0)."; exit 1; }

checktext:
	@if command -v python3 >/dev/null 2>&1; then \
		python3 tools/check_ui_text.py || exit 1; \
	else echo "[WARN] python3 not found - ui_text width check skipped"; fi

$(BUILD):
	-mkdir -p $(BUILD)

$(REL):
	-mkdir -p $(REL)

HEADERS := $(wildcard source/*.h) $(BUILD)/mod_version.h

ifneq ($(LANG),zh)
FONT12 := build/font12.bin build/font12-metrics.bin
build/font12.bin: ../mod/font12/font12.txt ../tools/font12-pack.py | $(BUILD)
	python3 ../tools/font12-pack.py -i ../mod/font12/font12.txt -o build/font12.bin -m build/font12-metrics.bin
build/font12-metrics.bin: build/font12.bin
FONT12 += build/font12_ezf.bin build/font12_ezf-metrics.bin
build/font12_ezf.bin: source/asc12x6.c tools/ezf-pack.py build/font12.bin
	python3 tools/ezf-pack.py source/asc12x6.c build/font12.bin build/font12-metrics.bin build/font12_ezf.bin build/font12_ezf-metrics.bin
build/font12_ezf-metrics.bin: build/font12_ezf.bin
FONT12 += build/font12_slim.bin build/font12_slim-metrics.bin
build/font12_slim.bin: ../mod/font12/font12_dv.txt ../tools/font12-pack.py | $(BUILD)
	python3 ../tools/font12-pack.py -i ../mod/font12/font12_dv.txt -o build/font12.bin -m build/font12_slim-metrics.bin --mono 6
build/font12_slim-metrics.bin: build/font12_slim.bin
$(BUILD)/font12_data.o: $(FONT12)
endif

$(BUILD)/mod_version.h: VERSION | $(BUILD)
	printf '#define MOD_VERSION "%s"\n' "$$(head -1 VERSION)" > $@

$(BUILD)/%.o : source/%.c $(HEADERS) | $(BUILD)
	-@rm -f $@
	$(LCC) -c -o $@ $< $(CFLAGS)
	@test -f $@ -a $@ -nt $< || { echo "[ERROR] compile failed: $<"; exit 1; }

$(BUILD)/debug.inc: FORCE | $(BUILD)
	@printf '        MOD_DEBUG = %s\n        ROM_CHECK = %s\n' "$(DEBUGVAL)" "$(ROMCHECK)" > $@.new
	@cmp -s $@.new $@ && rm -f $@.new || mv -f $@.new $@
FORCE:

$(BUILD)/%.o : source/%.s $(BUILD)/debug.inc | $(BUILD)
	-@rm -f $@
	$(LCC) -Wa-I$(BUILD) -c -o $@ $<
	@test -f $@ -a $@ -nt $< || { echo "[ERROR] assemble failed: $<"; exit 1; }

$(TARGET): $(OBJS) makefile | $(BUILD)
	$(LCC) -o $@ $(OBJS) $(LDFLAGS) 2>&1 | tee $(BUILD)/link.log
	@if grep -q 'spans into the next' $(BUILD)/link.log; then echo 'ERROR: a bank is full (see above)'; rm -f $@; exit 1; fi

$(RELDAT): $(TARGET) | $(REL)
	-mkdir -p $(RELDIR)
	cp -f $< $@

clean:
	-rm -rf build

distclean: clean
	-rm -rf $(REL)

.PHONY: all clean distclean checktext checktoolchain FORCE
