# Builds the display's firmware as a Mac app window. Run: make run
# Needs Xcode's command line tools, and the firmware's libraries, which
# PlatformIO downloads the first time you build the firmware.
CODE := ..
LIBS := $(CODE)/.pio/libdeps/esp32-display
CORE := $(HOME)/.platformio/packages/framework-arduinoespressif32/cores/esp32
OUT  := build

ifeq ($(wildcard $(LIBS)/TFT_eSPI/TFT_eSPI.cpp)$(wildcard $(CORE)/WString.cpp),)
$(error Build the firmware once first (pio run -e esp32-display), so PlatformIO downloads its libraries)
endif

# The display settings (-DTFT_..., -DLOAD_...) come from platformio.ini.
TFT_FLAGS := $(shell sed -n '/^\[env:esp32-display\]/,/^\[env:selftest\]/p' $(CODE)/platformio.ini | sed 's/;.*//' | grep -oE '^ +-D[A-Za-z0-9_]+=[^ ]+')

FLAGS := -O1 -g -w -MMD -MP -DARDUINO=10819 -DARDUINOJSON_ENABLE_PROGMEM=0 $(TFT_FLAGS) \
  -DSIM_DATA='"$(CURDIR)/data"' \
  -I$(OUT)/core -Ishim -I$(OUT)/tft -I$(LIBS)/ArduinoJson/src -I$(LIBS)/StreamUtils/src \
  -I$(LIBS)/PNGdec/src -I$(LIBS)/FastLED/src -I$(CODE)/src
CXXFLAGS := -std=gnu++17 $(FLAGS)

APP  := $(patsubst $(CODE)/src/%.cpp,$(OUT)/app/%.o,$(wildcard $(CODE)/src/*.cpp))
LEDS := $(patsubst $(LIBS)/FastLED/src/%.cpp,$(OUT)/fastled/%.o,$(filter-out %/stub_main.cpp,$(wildcard $(LIBS)/FastLED/src/*.cpp)))
PNG  := $(OUT)/png/PNGdec.o $(patsubst $(LIBS)/PNGdec/src/%.c,$(OUT)/png/%.o,$(wildcard $(LIBS)/PNGdec/src/*.c))
COREO := $(addprefix $(OUT)/core/,WString.o Print.o Stream.o IPAddress.o stdlib_noniso.o)
SIM  := $(OUT)/sim/hardware.o $(OUT)/sim/network.o $(OUT)/sim/window.o
OBJ  := $(APP) $(LEDS) $(PNG) $(COREO) $(SIM) $(OUT)/tft/TFT_eSPI.o

all: $(OUT)/simulator

run: $(OUT)/simulator
	@$(OUT)/simulator

$(OUT)/simulator: $(OBJ)
	clang++ -o $@ $^ -framework Cocoa -lcurl

$(OBJ): $(OUT)/ready $(CODE)/platformio.ini Makefile

# Copies of the libraries that need small changes: the graphics library keeps
# pointers in 32-bit numbers, and only a few files of the Arduino core are used.
$(OUT)/ready: Makefile prepare.py
	python3 prepare.py $(LIBS)/TFT_eSPI $(CORE) $(OUT)
	@touch $@

$(OUT)/app/%.o: $(CODE)/src/%.cpp
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -c $< -o $@
$(OUT)/fastled/%.o: $(LIBS)/FastLED/src/%.cpp
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -include fastled_mac.h -c $< -o $@
$(OUT)/png/%.o: $(LIBS)/PNGdec/src/%.cpp
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -c $< -o $@
$(OUT)/png/%.o: $(LIBS)/PNGdec/src/%.c
	@mkdir -p $(@D)
	clang -O2 -w -c $< -o $@
$(OUT)/core/%.o: $(OUT)/ready
	clang++ $(CXXFLAGS) -c $(OUT)/core/$*.cpp -o $@
$(OUT)/core/stdlib_noniso.o: $(OUT)/ready
	clang $(FLAGS) -c $(OUT)/core/stdlib_noniso.c -o $@
$(OUT)/tft/TFT_eSPI.o: $(OUT)/ready
	clang++ $(CXXFLAGS) -c $(OUT)/tft/TFT_eSPI.cpp -o $@
$(OUT)/sim/%.o: src/%.cpp
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -c $< -o $@
$(OUT)/sim/%.o: src/%.mm
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -fobjc-arc -c $< -o $@

clean:
	rm -rf $(OUT)

.PHONY: all run clean
$(OBJ:.o=.d): ;
-include $(OBJ:.o=.d)
