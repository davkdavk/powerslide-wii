# Makefile for Wii (devkitPPC) - Powerslide Remake

# Check for devkitPPC
ifeq ($(strip $(DEVKITPPC)),)
$(error "Please set DEVKITPPC in your environment. export DEVKITPPC=/opt/devkitpro/devkitPPC")
endif

# Set DEVKITPRO
export DEVKITPRO	:=	/opt/devkitpro

include $(DEVKITPPC)/wii_rules

.DEFAULT_GOAL := all

# Project settings
TITLE		:=	PowerslideRemake
APP_ID		:=	PWSL0000
VERSION		:=	1.0
TARGET		:=	powerslide
BUILD		:=	wii_build
OBJ_DIR		:=	$(BUILD)/obj

# Compiler flags
CFLAGS		:=	-g -O2 -Wall $(MACHDEP) \
			-Iwii_stubs/OGRE \
			-Iwii_stubs/OIS \
			-Iwii_stubs/AL \
			-Iwii_stubs/SFML \
			-Iwii_stubs \
			-I. \
			-Iorig_src \
			-Iorig_src/includes \
			-Igame \
			-Igame/lua \
			-I$(LIBOGC_INC) $(INCLUDE) \
			-DNO_OPENAL -DWII -D__wii__ -DGEKKO -DNO_OGRE_PLUGINS -DOGRE_STATIC_LIB -DWII_FULL_BUILD -DWII_NATIVE_ASSET_PIPELINE -DPOWERSLIDE_ONLINE -DNDEBUG
# The game stores -1 in plain chars; PowerPC chars are unsigned by default.
CFLAGS		+=	-fsigned-char
# make VERBOSE=1 keeps the step by step log messages.
ifeq ($(VERBOSE),1)
CFLAGS		+=	-DWII_VERBOSE_LOG
endif
# make TESTS=1 adds timers and a repeatable physics run (see Physics::timeStep).
ifeq ($(TESTS),1)
CFLAGS		+=	-DWII_PROFILE -DWII_PHYSICS_TEST
endif

CXXFLAGS	:=	$(CFLAGS) -fno-exceptions -fno-rtti -std=gnu++17

# Linker
export LD	:=	$(CXX)


# Libraries - order matters!
LIBS		:=	-lfat -lasnd -lwiiuse -lbte -logc -lm

# Library paths  
LIBPATHS	:=	-L$(LIBOGC_LIB) -L$(DEVKITPPC)/lib

# Source files (relative paths: CURDIR may contain spaces)
ORIG_SOURCES	:=	$(shell find orig_src -name '*.cpp')
STUB_SOURCES	:=	$(shell find wii_stubs -name '*.cpp')
# The network code is shared with the Xbox 360.
SOURCES		:=	$(ORIG_SOURCES) $(STUB_SOURCES) x360/net/multislider_small.cpp

# Object files - mirror source tree under build/obj
OBJS		:=	$(patsubst %.cpp,$(OBJ_DIR)/%.o,$(SOURCES))

# Output files
ELF		:=	$(BUILD)/$(TARGET).elf
DOL		:=	$(BUILD)/$(TARGET).dol
MAP_FILE	:=	$(BUILD)/$(TARGET).map

LDFLAGS		:=	-g $(MACHDEP) -Wl,-Map,$(MAP_FILE) -T $(DEVKITPPC)/powerpc-eabi/lib/rvl.ld

# Ensure build directories exist
$(BUILD):
	@mkdir -p $(BUILD)

$(OBJ_DIR): | $(BUILD)
	@mkdir -p $(OBJ_DIR)

# Compile source files
$(OBJ_DIR)/%.o: %.cpp | $(OBJ_DIR)
	@mkdir -p $(dir $@)
	@echo "Compiling $<"
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Link step
$(ELF): $(OBJS) | $(BUILD)
	@echo "Linking $@"
	$(LD) $^ $(LDFLAGS) $(LIBPATHS) $(LIBS) -o $@

$(DOL): $(ELF)
	@echo "Creating DOL..."
	$(DEVKITPRO)/tools/bin/elf2dol $< $@
	@ls -la $@

.PHONY: clean info all

all:	$(ELF) $(DOL)

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).dol

info:
	@echo "Title: $(TITLE)"
	@echo "App ID: $(APP_ID)"
	@echo "Version: $(VERSION)"
	@echo "DEVKITPPC: $(DEVKITPPC)"
	@echo "LIBOGC: $(LIBOGC_INC)"

# The files for the SD card, as a zip for a release. Holds no game data.
dist: all
	rm -rf $(BUILD)/dist $(BUILD)/powerslide-remake-wii.zip
	mkdir -p $(BUILD)/dist/apps/powerslide/licenses
	cp $(BUILD)/powerslide.dol $(BUILD)/dist/apps/powerslide/boot.dol
	cp hbc/meta.xml hbc/icon.png LICENSE $(BUILD)/dist/apps/powerslide/
	cp licenses/* $(BUILD)/dist/apps/powerslide/licenses/
	cd $(BUILD)/dist && zip -qr ../powerslide-remake-wii.zip apps

.PHONY: dist
