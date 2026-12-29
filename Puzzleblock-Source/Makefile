ifeq ($(strip $(DEVKITARM)),)
$(error Set DEVKITARM: install devkitPro "3ds-dev")
endif
include $(DEVKITARM)/3ds_rules

TARGET := blockpuzzle
B      := build
ARCH   := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS := -g -O2 -ffunction-sections $(ARCH) -D__3DS__ -D_GNU_SOURCE -I$(CTRULIB)/include -Isource -Iquickjs -I$(B)
LDFLAGS := -specs=3dsx.specs $(ARCH) -Wl,--gc-sections
LIBS   := -L$(CTRULIB)/lib -lcitro2d -lcitro3d -lctru -lm
OBJS   := $(addprefix $(B)/,main.o quickjs.o libregexp.o libunicode.o dtoa.o gen.js.o scream.bin.o bg.bin.o music.bin.o)

all: $(TARGET).3dsx
$(B):
	mkdir -p $(B)
$(B)/gen_js.h: $(B)/gen.js.o
	@test -f $@
$(B)/gen.js.o: data/gen.js | $(B)
	bin2s -a 4 -H $(B)/gen_js.h $< | $(AS) -o $(B)/gen.js.o
$(B)/scream_bin.h: $(B)/scream.bin.o
	@test -f $@
$(B)/scream.bin.o: data/scream.bin | $(B)
	bin2s -a 4 -H $(B)/scream_bin.h $< | $(AS) -o $(B)/scream.bin.o
$(B)/music_bin.h: $(B)/music.bin.o
	@test -f $@
$(B)/music.bin.o: data/music.bin | $(B)
	bin2s -a 4 -H $(B)/music_bin.h $< | $(AS) -o $(B)/music.bin.o
$(B)/bg_bin.h: $(B)/bg.bin.o
	@test -f $@
$(B)/bg.bin.o: data/bg.bin | $(B)
	bin2s -a 4 -H $(B)/bg_bin.h $< | $(AS) -o $(B)/bg.bin.o
$(B)/main.o: source/main.c source/puzzles.h $(B)/gen_js.h $(B)/scream_bin.h $(B)/bg_bin.h $(B)/music_bin.h
	$(CC) $(CFLAGS) -Wall -c $< -o $@
$(B)/%.o: quickjs/%.c | $(B)
	$(CC) $(CFLAGS) -w -c $< -o $@
$(TARGET).elf: $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) $(LIBS) -o $@
$(TARGET).3dsx: $(TARGET).elf
clean:
	rm -rf $(B) $(TARGET).elf $(TARGET).3dsx $(TARGET).smdh
