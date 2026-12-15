TARGET = minecraft_psp_e

SRCS   = $(wildcard source/*.cpp) $(wildcard source/java/*.cpp)
SRCS_C = $(wildcard source/*.c)
PNGS   = $(wildcard graphics/*.png)

XMS_MUSIC  = $(wildcard audio/music/*.xm)

GFX_CPPS = $(patsubst graphics/%.png, obj/gfx/%.cpp, $(PNGS))

OBJS = $(patsubst graphics/%.png, obj/%.o, $(PNGS)) \
       $(patsubst source/%.cpp, obj/%.o, $(SRCS)) \
       $(patsubst source/%.c, obj/%.o, $(SRCS_C))

INCDIR = include obj/gfx
CFLAGS = -O2 -G0 -Wall
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti -fpermissive
ASFLAGS = $(CFLAGS)

LIBS = -lstdc++ -lpspgum -lpspgu -lpspaudio -lm
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Minecraft: Playstation Portable Edition
PSP_EBOOT_ICON = ICON0.png

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

obj/gfx/%.cpp: graphics/%.png
	@mkdir -p $(dir $@)
	python3 png2psp.py $< $@ $*

obj/%.o: obj/gfx/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

obj/%.o: source/%.cpp $(GFX_CPPS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

obj/%.o: source/%.c $(GFX_CPPS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# Audio is NOT compiled in. "make dist" builds a ready-to-copy folder:
#   dist/EBOOT.PBP  +  dist/audio/{music,sfx}/...
.PHONY: dist
dist: EBOOT.PBP
	@mkdir -p dist/audio/music dist/audio/sfx/grass dist/audio/sfx/stone
	cp EBOOT.PBP dist/
	cp $(XMS_MUSIC) dist/audio/music/
	cp audio/sfx/*.wav dist/audio/sfx/
	cp audio/sfx/grass/*.wav dist/audio/sfx/grass/
	cp audio/sfx/stone/*.wav dist/audio/sfx/stone/