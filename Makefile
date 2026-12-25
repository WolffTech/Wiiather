#---------------------------------------------------------------------------------
# Wiiather: based on the devkitPro Wii application template.
#---------------------------------------------------------------------------------
.SUFFIXES:

export DEVKITPRO ?= /opt/devkitpro
export DEVKITPPC ?= $(DEVKITPRO)/devkitPPC

ifneq ($(MAKECMDGOALS),validate-grids)
include $(DEVKITPPC)/wii_rules
endif

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing binary files embedded with bin2o
# INCLUDES is a list of directories containing extra header files
#---------------------------------------------------------------------------------
TARGET		:=	wiiather
BUILD		:=	build
SOURCES		:=	source source/audio source/gen source/util source/net source/weather source/render source/screens
DATA		:=	data data/maps
INCLUDES	:=	source source/gen
DIST		:=	dist/apps/wiiather
# Release builds pass the tag's version from a clean tree, e.g.
# make clean dist VERSION=1.2.0. Objects are not rebuilt when it changes.
VERSION		?=	dev

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
CFLAGS		=	-g -O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter $(MACHDEP) $(INCLUDE) \
			-DWIIATHER_VERSION='"$(VERSION)"'
CXXFLAGS	=	$(CFLAGS)
LDFLAGS		=	-g $(MACHDEP) -Wl,-Map,$(notdir $@).map

#---------------------------------------------------------------------------------
# any extra libraries we wish to link with the project
#---------------------------------------------------------------------------------
LIBS	:=	-lgrrlib -lpngu -lfreetype -lbz2 -lbrotlidec -lbrotlicommon -lpng16 -ljpeg -lz \
			-lmbedtls -lmbedx509 -lmbedcrypto -ljansson \
			-lfat -lwiiuse -lbte -lasnd -lmad -logc -lm

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:=	$(PORTLIBS)

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
					$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

export LD	:=	$(CC)

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES))
export OFILES_SOURCES := $(CFILES:.c=.o)
export OFILES := $(OFILES_BIN) $(OFILES_SOURCES)

export HFILES := $(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES), -iquote $(CURDIR)/$(dir)) \
					$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
					-I$(CURDIR)/$(BUILD) \
					-I$(LIBOGC_INC)

export LIBPATHS	:= -L$(LIBOGC_LIB) $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

.PHONY: $(BUILD) clean run dist test validate-grids

#---------------------------------------------------------------------------------
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile
	$(SILENTCMD)python3 tools/pad_dol.py $(OUTPUT).dol

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).dol dist

#---------------------------------------------------------------------------------
# Host-side tests for the platform-independent logic.
HOST_CC		?=	cc
TEST_LIB	:=	source/weather/obs.c source/weather/forecast.c source/util/utc.c source/util/scroll_timing.c source/util/rotation.c source/util/file_write.c source/weather/products.c
TEST_LIB	+=	source/weather/latest_obs.c source/weather/sun_moon.c source/weather/alerts.c source/weather/hourly.c
TEST_LIB	+=	source/net/ca_bundle.c source/config.c source/weather/location.c source/gen/stations_gen.c source/gen/zips_gen.c
TEST_LIB	+=	source/weather/regional.c source/gen/regional_cities_gen.c
TEST_LIB	+=	source/weather/spc.c source/weather/radar.c source/weather/units.c source/net/http_cache.c
TESTS		:=	$(patsubst tests/%.c,$(BUILD)/host/%,$(wildcard tests/test_*.c))

test: $(TESTS)
	@for t in $(TESTS); do echo $$t; $$t || exit 1; done
	python3 -m unittest discover -s tests -p 'test_*.py'

WS4KP ?= ../ws4kp
validate-grids:
	python3 tools/validate_grids.py "$(WS4KP)"

$(BUILD)/host/test_diagnostics: source/screens/diagnostics.c
$(BUILD)/host/test_format: source/weather/format.c source/weather/stations.c
$(BUILD)/host/test_home: source/weather/home.c
$(BUILD)/host/test_startup: source/util/startup_timing.c

$(BUILD)/host/%: tests/%.c $(TEST_LIB) $(wildcard source/*.h source/net/*.h source/weather/*.h source/util/*.h)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=gnu11 -Wall -Wextra -Werror -iquote source -iquote source/gen -Itests/include -o $@ $(filter %.c,$^) -lm

#---------------------------------------------------------------------------------
run: $(BUILD)
	wiiload $(TARGET).dol

#---------------------------------------------------------------------------------
# Homebrew Channel layout: copy dist/apps to the root of the SD card.
dist: $(BUILD)
	@mkdir -p $(DIST)
	@cp $(OUTPUT).dol $(DIST)/boot.dol
	@cmp $(OUTPUT).dol $(DIST)/boot.dol
	@cp meta/icon.png LICENSE THIRD_PARTY_NOTICES.md $(DIST)/
	@sed -e 's|<version>.*</version>|<version>$(VERSION)</version>|' \
		-e "s|<release_date>.*</release_date>|<release_date>$$(date -u +%Y%m%d%H%M%S)</release_date>|" \
		meta/meta.xml > $(DIST)/meta.xml
	@echo dist ... $(DIST)

#---------------------------------------------------------------------------------
else

DEPENDS	:=	$(OFILES:.o=.d)

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
$(OUTPUT).dol: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)

$(OFILES_SOURCES) : $(HFILES)

#---------------------------------------------------------------------------------
%.png.o	%_png.h :	%.png
	@echo $(notdir $<)
	$(bin2o)

%.pem.o	%_pem.h :	%.pem
	@echo $(notdir $<)
	$(bin2o)

%.pcm.o	%_pcm.h :	%.pcm
	@echo $(notdir $<)
	$(bin2o)

-include $(DEPENDS)

#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------
