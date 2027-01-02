# Powerslide for Linux and Windows. Needs a C++ compiler, python3 and SDL2:
#   make -C pc                                                                    Linux, with the system's SDL2
#   make -C pc CXX=x86_64-w64-mingw32-g++ OUT=win_build NAME=PowerslideRT.exe SDL="$(...)" SDL_LIBS="..."
#   make -C pc CXX="zig c++ -target aarch64-macos.14.0" OUT=mac_build EXTRA=-Imac SDL="-F... -DSDL_..." SDL_LIBS="-F... -framework SDL2"    macOS, with pc/mac/Info.plist
# It needs glslangValidator and the headers of Vulkan 1.3 too (glslang-tools and libvulkan-dev, or -I in SDL).
# SDL is what the compiler needs to find its headers, SDL_LIBS what the linker needs.
SDL      ?= $(shell sdl2-config --cflags)
SDL_LIBS ?= $(shell sdl2-config --libs)
OUT      ?= linux_build
NAME     ?= PowerslideRT

ROOT    := ..
SKIP    := wii_stubs/stubs.cpp wii_stubs/GameMain.cpp wii_stubs/WiiInput.cpp
GAME    := $(filter-out $(SKIP),$(patsubst $(ROOT)/%,%,$(shell find $(ROOT)/orig_src $(ROOT)/wii_stubs -name '*.cpp'))) x360/net/multislider_small.cpp
OWN     := $(wildcard *.cpp)
SHADERS := $(wildcard shaders/*)

# The game's code is the Xbox 360 version's (X360, and WII for all consoles); the few places that differ here ask for PC.
FLAGS   := -O2 -g -fsigned-char -ffp-contract=off -fno-exceptions -fno-rtti -std=gnu++17 -Wall -Wno-unused \
           -I. -I$(ROOT)/x360/include -I$(ROOT)/x360 -I$(OUT) -I$(ROOT)/wii_stubs/OGRE -I$(ROOT)/wii_stubs/OIS -I$(ROOT)/wii_stubs/AL -I$(ROOT)/wii_stubs/SFML \
           -I$(ROOT)/wii_stubs -I$(ROOT) -I$(ROOT)/orig_src -I$(ROOT)/orig_src/includes -I$(ROOT)/game -I$(ROOT)/game/lua \
           -DPC -DNO_OPENAL -DX360 -DWII -DNO_OGRE_PLUGINS -DOGRE_STATIC_LIB -DWII_FULL_BUILD -DWII_NATIVE_ASSET_PIPELINE -DPOWERSLIDE_ONLINE -DNDEBUG $(EXTRA)

OBJ     := $(addprefix $(OUT)/game/,$(GAME:.cpp=.o)) $(addprefix $(OUT)/own/,$(OWN:.cpp=.o))

$(OUT)/$(NAME): $(OBJ)
	$(CXX) $(OBJ) $(SDL_LIBS) $(LINK) -o $@

$(OUT)/shaders.h: make_shaders.py $(SHADERS)
	@mkdir -p $(@D)
	python3 make_shaders.py > $@.new && mv $@.new $@

$(OUT)/game/%.o: $(ROOT)/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(FLAGS) -include files.h -w -MMD -c $< -o $@
$(OUT)/own/%.o: %.cpp $(OUT)/shaders.h
	@mkdir -p $(@D)
	$(CXX) $(FLAGS) $(SDL) -MMD -c $< -o $@

-include $(OBJ:.o=.d)

clean:
	rm -rf $(OUT)
.PHONY: clean
