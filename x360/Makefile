# Powerslide Remake for the Xbox 360. Needs xsdk (github.com/xenosworks/xsdk) and its compiler:
#   make -C x360 XSDK=~/xsdk XSDK_TOOLCHAIN=~/xsdk-gcc
XSDK           ?= $(HOME)/xsdk
XSDK_TOOLCHAIN ?= $(HOME)/xsdk-gcc
PREFIX  := $(XSDK_TOOLCHAIN)/bin/powerpc-xsdk-elf-
CXX     := $(PREFIX)g++
VERSION := 0.1.0.0

ROOT    := ..
OUT     := x360_build
# The Wii's own start, pads and old test game.
SKIP    := wii_stubs/stubs.cpp wii_stubs/GameMain.cpp wii_stubs/WiiInput.cpp
GAME    := $(filter-out $(SKIP),$(patsubst $(ROOT)/%,%,$(shell find $(ROOT)/orig_src $(ROOT)/wii_stubs -name '*.cpp')))
OWN     := $(wildcard *.cpp net/*.cpp)
SHADERS := $(wildcard shaders/*.vert shaders/*.frag)

# WII chooses the console version of the game's code; the few places that differ here ask for X360.
CXXFLAGS := -O2 -g -mcpu=cell -fno-pic -fsigned-char -fno-exceptions -fno-rtti -std=gnu++17 -Wall -Wno-unused \
           -Iinclude -I. -I$(OUT) -I$(ROOT)/wii_stubs/OGRE -I$(ROOT)/wii_stubs/OIS -I$(ROOT)/wii_stubs/AL -I$(ROOT)/wii_stubs/SFML \
           -I$(ROOT)/wii_stubs -I$(ROOT) -I$(ROOT)/orig_src -I$(ROOT)/orig_src/includes -I$(ROOT)/game -I$(ROOT)/game/lua -I$(XSDK)/include \
           -DNO_OPENAL -DX360 -DWII -DNO_OGRE_PLUGINS -DOGRE_STATIC_LIB -DWII_FULL_BUILD -DWII_NATIVE_ASSET_PIPELINE -DPOWERSLIDE_ONLINE -DNDEBUG $(EXTRA)
LDFLAGS := -static -nostdlib -T $(XSDK)/src/xsdk.ld -Wl,-Map,$(OUT)/powerslide.map,--wrap=fopen,--wrap=open,--wrap=stat,--wrap=remove

OBJ     := $(addprefix $(OUT)/game/,$(GAME:.cpp=.o)) $(addprefix $(OUT)/own/,$(OWN:.cpp=.o))

all: $(OUT)/default.xex

$(OUT)/default.xex: $(OUT)/powerslide.elf
	$(PREFIX)objdump -d $< | python3 $(XSDK)/tools/xenia_scan.py
	python3 $(XSDK)/tools/elf2xex.py --title-id 0x50575331 --title-name "Powerslide Remake" --version $(VERSION) $< $@

$(OUT)/powerslide.elf: $(OBJ) $(XSDK)/build/libxsdk.a
	$(CXX) $(LDFLAGS) $(OBJ) -Wl,--start-group $(XSDK)/build/libxsdk.a -lstdc++ -lc -lm -lgcc -Wl,--end-group -o $@

$(OUT)/shaders.h: $(SHADERS)
	@mkdir -p $(@D)
	python3 $(XSDK)/tools/build_shaders.py --output $@ $(SHADERS)

$(OUT)/game/%.o: $(ROOT)/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -w -MMD -c $< -o $@
$(OUT)/own/%.o: %.cpp $(OUT)/shaders.h
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -MMD -c $< -o $@

-include $(OBJ:.o=.d)

clean:
	rm -rf $(OUT)
.PHONY: all clean
