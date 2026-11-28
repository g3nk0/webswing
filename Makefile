.SUFFIXES:

ifeq ($(strip $(DEVKITARM)),)
$(error "DEVKITARM n'est pas defini")
endif

TARGET   := webswing
CTRULIB  := $(DEVKITPRO)/libctru
ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS   := -g -Wall -O2 -mword-relocations -fomit-frame-pointer -ffunction-sections $(ARCH) \
            -DARM11 -D_3DS -D__3DS__ -I$(CTRULIB)/include
LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -L$(CTRULIB)/lib
LIBS     := -lctru -lm

CC := $(DEVKITARM)/bin/arm-none-eabi-gcc

all: $(TARGET).3dsx

$(TARGET).elf: main.c
	$(CC) $(CFLAGS) main.c $(LDFLAGS) $(LIBS) -o $@

$(TARGET).smdh:
	$(DEVKITPRO)/tools/bin/smdhtool --create "Web Swing" "Petit jeu de swing en 3D" "Moi" $(CTRULIB)/default_icon.png $@

$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh
	$(DEVKITPRO)/tools/bin/3dsxtool $(TARGET).elf $@ --smdh=$(TARGET).smdh

clean:
	rm -f $(TARGET).elf $(TARGET).smdh $(TARGET).3dsx
