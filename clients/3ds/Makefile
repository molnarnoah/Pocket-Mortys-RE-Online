# Pocket Mortys RE - 3DS client. Needs devkitARM with libctru, citro2d/citro3d and the
# 3ds-curl + 3ds-mbedtls portlibs:  (dkp-)pacman -S 3ds-dev 3ds-curl 3ds-mbedtls
# `make` builds pocket-mortys-re.3dsx (Homebrew Launcher). `make test` runs the host tests (gcc).

ifeq ($(strip $(DEVKITARM)),)
ifneq ($(MAKECMDGOALS),test)
$(error DEVKITARM is not set - install devkitPro (https://devkitpro.org/wiki/Getting_Started) or run `make test`)
endif
else
include $(DEVKITARM)/3ds_rules
endif

TARGET      := pocket-mortys-re
APP_TITLE   := Pocket Mortys RE
APP_DESCRIPTION := Fan port - online client
APP_AUTHOR  := Pocket Mortys RE
ICON        := icon.png

SOURCES     := source
ROMFS       := romfs
BUILD       := build

ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS   := -g -O2 -Wall -Wno-unused-function -mword-relocations -ffunction-sections $(ARCH) -D__3DS__ \
            -I$(CURDIR)/$(SOURCES) -I$(PORTLIBS)/include -I$(CTRULIB)/include
LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(BUILD)/$(TARGET).map
LIBDIRS  := -L$(PORTLIBS)/lib -L$(CTRULIB)/lib
LIBS     := -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lcitro2d -lcitro3d -lctru -lm

CFILES   := $(wildcard $(SOURCES)/*.c)
OFILES   := $(patsubst $(SOURCES)/%.c,$(BUILD)/%.o,$(CFILES))

.PHONY: all clean test

all: $(TARGET).3dsx

$(BUILD):
	@mkdir -p $@

$(BUILD)/%.o: $(SOURCES)/%.c | $(BUILD)
	@echo $(notdir $<)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OFILES)
	$(CC) $(LDFLAGS) $(OFILES) $(LIBDIRS) $(LIBS) -o $@

$(TARGET).smdh: $(ICON)
	smdhtool --create "$(APP_TITLE)" "$(APP_DESCRIPTION)" "$(APP_AUTHOR)" $(ICON) $@

$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh
	3dsxtool $(TARGET).elf $@ --smdh=$(TARGET).smdh --romfs=$(ROMFS)

# Host tests: the platform-independent code (JSON reader, API client) against a fake transport.
test:
	@mkdir -p $(BUILD)/host
	gcc -std=c11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I$(SOURCES) \
		$(SOURCES)/json.c $(SOURCES)/api.c tests/host_test.c -o $(BUILD)/host/host_test
	./$(BUILD)/host/host_test

clean:
	rm -rf $(BUILD) $(TARGET).3dsx $(TARGET).elf $(TARGET).smdh
