# onyxshell-return: маленька програма для hbmenu — вмикає onyxshell назад і перезавантажує консоль.
.SUFFIXES:
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif
TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

TARGET		:=	onyxshell
BUILD		:=	build
SOURCES		:=	source
INCLUDES	:=	../source
APP_TITLE	:=	Onyx Shell
APP_AUTHOR	:=	onyxshell
APP_VERSION	:=	1.0

ARCH	:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS	:=	-g -Wall -Wextra -O2 -ffunction-sections $(ARCH) $(INCLUDE) -D__SWITCH__
LDFLAGS	=	-specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)
LIBS	:=	-lnx
LIBDIRS	:=	$(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)
export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR	:=	$(CURDIR)/$(BUILD)
CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
export LD	:=	$(CC)
export OFILES	:=	$(CFILES:.c=.o)
export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) $(foreach dir,$(LIBDIRS),-I$(dir)/include) -I$(CURDIR)/$(BUILD)
export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export NROFLAGS	+=	--nacp=$(CURDIR)/$(TARGET).nacp
export APP_ICON	:=	$(TOPDIR)/../icon.jpg
export NROFLAGS	+=	--icon=$(APP_ICON) --romfsdir=$(CURDIR)/$(BUILD)/recovery
.PHONY: $(BUILD) clean all
all: $(BUILD)
$(BUILD):
	@mkdir -p $@/recovery
	@cp -p ../core/onyxcore.nsp ../overlay/onyxoverlay.nsp ../loader/onyxloader.nsp ../onyxshell.nro $@/recovery/
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile
clean:
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf
else
DEPENDS	:=	$(OFILES:.o=.d)
all	:	$(OUTPUT).nro
$(OUTPUT).nro	:	$(OUTPUT).elf $(OUTPUT).nacp $(APP_ICON) $(wildcard recovery/*) $(TOPDIR)/Makefile
$(OUTPUT).elf	:	$(OFILES)
-include $(DEPENDS)
endif
