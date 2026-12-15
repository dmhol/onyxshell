#---------------------------------------------------------------------------------
# onyxloader — завантажувач .nro для onyxshell. Стоїть на місці редактора Mii:
# atmosphere/contents/0100000000001009/exefs.nsp. Збірка: make -> onyxloader.nsp
#---------------------------------------------------------------------------------
.SUFFIXES:
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif
TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

TARGET		:=	onyxloader
BUILD		:=	build
SOURCES		:=	source
DATA		:=
INCLUDES	:=	include
CONFIG_JSON	:=	onyxloader.json

ARCH	:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS	:=	-g -Wall -Wextra -Wno-unused-parameter -O2 -ffunction-sections $(ARCH) $(INCLUDE) -D__SWITCH__
ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map) -Wl,--wrap=exit
LIBS	:=	-lnx
LIBDIRS	:=	$(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)
export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR	:=	$(CURDIR)/$(BUILD)
CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
export LD	:=	$(CC)
export OFILES	:=	$(CFILES:.c=.o) $(SFILES:.s=.o)
export INCLUDE	:=	$(foreach dir,$(LIBDIRS),-I$(dir)/include) -I$(CURDIR)/$(BUILD)
export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export APP_JSON	:=	$(TOPDIR)/$(CONFIG_JSON)
.PHONY: $(BUILD) clean all
all: $(BUILD)
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile
clean:
	@rm -fr $(BUILD) $(TARGET).nsp $(TARGET)_app.nsp $(TARGET)_app.npdm $(TARGET).nso $(TARGET).npdm $(TARGET).elf
else
DEPENDS	:=	$(OFILES:.o=.d)
all	:	$(OUTPUT).nsp $(OUTPUT)_app.nsp
$(OUTPUT).nsp	:	$(OUTPUT).nso $(OUTPUT).npdm
# той самий код для слоту гри (форвардер Kefir Hub): інший main.npdm — ID застосунку, пам'ять гри
$(OUTPUT)_app.nsp	:	$(OUTPUT).nso $(TOPDIR)/onyxloader_app.json
	@npdmtool $(TOPDIR)/onyxloader_app.json $(OUTPUT)_app.npdm
	@rm -rf exefs_app && mkdir exefs_app && cp $(OUTPUT).nso exefs_app/main && cp $(OUTPUT)_app.npdm exefs_app/main.npdm
	@build_pfs0 exefs_app $@
	@echo built ... $(notdir $@)
$(OUTPUT).nso	:	$(OUTPUT).elf
$(OUTPUT).elf	:	$(OFILES)
-include $(DEPENDS)
endif
