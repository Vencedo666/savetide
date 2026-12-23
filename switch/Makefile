# Compila o app do Switch. Precisa do devkitPro (ou: docker run --rm -v $PWD:/w -w /w devkitpro/devkita64 make)
VERSION  := 0.9.1
export DEVKITPRO ?= /opt/devkitpro
PREFIX   := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
PORTLIBS := $(DEVKITPRO)/portlibs/switch
TOOLS    := $(DEVKITPRO)/tools/bin
PKG      := PKG_CONFIG_LIBDIR=$(PORTLIBS)/lib/pkgconfig pkg-config
ARCH     := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
LIBS      = -lwebpdemux $(shell $(PKG) --static --libs SDL2_ttf SDL2_image libcurl sdl2 zlib) -lwebp -lnx
CXXFLAGS  = $(ARCH) -std=gnu++20 -O2 -g -ffunction-sections -Wall -Wno-misleading-indentation -Wno-parentheses -D__SWITCH__ -DVERSION='"$(VERSION)"' \
            -I$(DEVKITPRO)/libnx/include -I$(PORTLIBS)/include -I$(PORTLIBS)/include/SDL2
OBJ := build/core.o build/gdrive.o build/covers.o build/update.o build/native.o build/main.o

build/savetide.nro: build/savetide.elf icon.jpg $(wildcard romfs/*) ../pc/ui/en.txt
	cp ../pc/ui/en.txt romfs/en.txt
	$(TOOLS)/nacptool --create "SaveTide" "Vencedo" "$(VERSION)" build/savetide.nacp
	$(TOOLS)/elf2nro $< $@ --icon=icon.jpg --nacp=build/savetide.nacp --romfsdir=romfs
build/savetide.elf: $(OBJ)
	$(PREFIX)g++ -specs=$(DEVKITPRO)/libnx/switch.specs $(ARCH) -g -Wl,--gc-sections $(OBJ) -L$(PORTLIBS)/lib -L$(DEVKITPRO)/libnx/lib $(LIBS) -o $@
build/%.o: src/%.cpp src/core.hpp src/gfx.hpp src/lang.hpp
	@mkdir -p build
	$(PREFIX)g++ $(CXXFLAGS) -c $< -o $@
clean:
	rm -rf build
.PHONY: clean
