# JARONA! para PS3 - Makefile (PSL1GHT / ps3dev)
#
#   make          -> JARONA.self  (para probar con RPCS3 o con ps3load)
#   make pkg      -> JARONA.pkg   (instalable en la PS3 con HEN: copia los datos de ../data dentro)
#
# Necesita las variables PS3DEV y PSL1GHT (las pone el instalador de ps3dev o su imagen de Docker).
# game.c y mixer.c son los MISMOS de la version de PS2 (../src); solo cambia la capa de plataforma (source/).
#
# Basado en los Makefile de ejemplo de PSL1GHT (samples/graphics/blit): se incluye
# $(PSL1GHT)/ppu_rules (antes: $(PSL1GHT)/host/ppu.mk, que ya no existe).

.SUFFIXES:

ifeq ($(strip $(PSL1GHT)),)
$(error "PSL1GHT must be set in the environment.")
endif

include $(PSL1GHT)/ppu_rules

# Por si la version del SDK no define estas variables
PORTLIBS       ?= $(PS3DEV)/portlibs/ppu
LIBPSL1GHT_INC ?= -I$(PSL1GHT)/ppu/include -I$(PORTLIBS)/include
LIBPSL1GHT_LIB ?= -L$(PSL1GHT)/ppu/lib -L$(PORTLIBS)/lib

TARGET    := JARONA
BUILD     := build
SOURCE    := source ../src
INCLUDE_DIRS := ../src
DATA      :=
LIBDIRS   := $(PORTLIBS)
LIBS      := -lrsx -lgcm_sys -laudio -lio -lsysutil -lrt -llv2 -lm

TITLE     := Click the Flowery!
APPID     := JARO00001
CONTENTID := UP0001-$(APPID)_00-0000000000000000
PKGFILES  := $(CURDIR)/release
ICON0     := $(CURDIR)/ICON0.PNG
SFOXML    := $(CURDIR)/sfo.xml

CFLAGS    = -O2 -DJARONA_HD -Wall -Wno-unused-function --std=gnu99 -mcpu=cell $(MACHDEP) $(INCLUDE)
CXXFLAGS  = $(CFLAGS)
LDFLAGS   = $(MACHDEP) -Wl,-Map,$(notdir $@).map

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT   := $(CURDIR)/$(TARGET)
export VPATH    := $(foreach dir,$(SOURCE),$(CURDIR)/$(dir))
export BUILDDIR := $(CURDIR)/$(BUILD)
export DEPSDIR  := $(BUILDDIR)

# Lista explicita: ../src tambien contiene main_ps2.c, que NO debe compilarse aqui
CFILES    := main_ps3.c soft_gfx.c game.c mixer.c
CXXFILES  :=
SFILES    :=
BINFILES  :=
VCGFILES  :=

export LD := $(CC)

export OFILES := $(CFILES:.c=.o)

# Lista final de -I (incluye las cabeceras de PSL1GHT). Se exporta al make interno;
# por eso los directorios se guardan en INCLUDE_DIRS y no en INCLUDE (el make interno
# volveria a asignar INCLUDE y pisaria esta lista).
export INCLUDE := $(foreach dir,$(INCLUDE_DIRS),-I$(CURDIR)/$(dir)) \
                  $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                  -I$(CURDIR)/$(BUILD) \
                  $(LIBPSL1GHT_INC)

export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib) \
                   $(LIBPSL1GHT_LIB)

.PHONY: $(BUILD) clean pkg run prepare

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo "[RM]  $(notdir $(OUTPUT))"
	@rm -rf $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).fake.self $(OUTPUT)*.pkg release

# Copia los datos del juego (../data) dentro del paquete: USRDIR/data
# Solo los ficheros que el juego realmente lee (los .PCM sueltos ya van dentro de SFX.DAT / .ULW)
prepare:
	@mkdir -p release/USRDIR/data
	@for f in TEX.DAT SFX.DAT TREE.DAT MUSICA.ULW SECRETO.ULW MUSICA_HD.ULW SECRETO_HD.ULW; do cp -f ../data/$$f release/USRDIR/data/ || exit 1; done

run: $(BUILD)
	@$(PS3LOADAPP) $(OUTPUT).self

pkg: prepare $(BUILD) $(OUTPUT).pkg

else

DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)

-include $(DEPENDS)

endif
