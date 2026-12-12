# Makefile sans tabulations (compatible copier-coller mobile)
ifeq ($(strip $(DEVKITARM)),)
$(error DEVKITARM non defini)
endif
include $(DEVKITARM)/3ds_rules
.RECIPEPREFIX := >
.DEFAULT_GOAL := all
CTRULIB ?= $(DEVKITPRO)/libctru
PORTLIBS ?= $(DEVKITPRO)/portlibs/3ds
TARGET := cleantube
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
LIBDIRS := $(PORTLIBS) $(CTRULIB)
INCLUDE := $(foreach d,$(LIBDIRS),-I$(d)/include)
LIBPATH := $(foreach d,$(LIBDIRS),-L$(d)/lib)
CFLAGS := -g -Wall -O2 -mword-relocations -ffunction-sections -fomit-frame-pointer $(ARCH) $(INCLUDE) -D__3DS__ -std=gnu11
LDFLAGS := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(TARGET).map
LIBS := -lcitro2d -lcitro3d -lctru -lm
ifneq ($(strip $(foreach d,$(LIBDIRS),$(wildcard $(d)/include/jpeglib.h))),)
LIBS := -lcitro2d -lcitro3d -ljpeg -lctru -lm
endif
SRC := $(wildcard *.c) $(wildcard source/*.c)
OBJ := $(SRC:.c=.o)

all: $(TARGET).3dsx

$(TARGET).elf: $(OBJ)
> $(CC) $(LDFLAGS) $(OBJ) $(LIBPATH) $(LIBS) -o $@

$(TARGET).3dsx: $(TARGET).elf
> 3dsxtool $< $@

%.o: %.c
> $(CC) $(CFLAGS) -c $< -o $@

clean:
> rm -f *.o source/*.o *.elf *.3dsx *.map
