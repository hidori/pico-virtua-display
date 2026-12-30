# Sketch name (same as the sketch folder name)
SKETCH = $(notdir $(CURDIR))

# Target boards
BOARDS = waveshare-rp2040-zero rpipico

# FQBN for each target board
FQBN_waveshare-rp2040-zero = rp2040:rp2040:waveshare_rp2040_zero
FQBN_rpipico = rp2040:rp2040:rpipico

# Board options (the UVC camera needs the Adafruit TinyUSB stack)
BOARD_OPTIONS = usbstack=tinyusb

# Core platforms used by the project
CORES ?= \
	rp2040:rp2040

# Libraries used by the project (for the sender: Adafruit TinyUSB, used by the virtual display, comes with the core)
LIBS ?= \
	"Adafruit SSD1306"

# arduino-cli with the project's configuration file
ARDUINO_CLI = arduino-cli --config-file arduino-cli.yaml

# Export directory of arduino-cli for the board (build/<FQBN with ':' replaced by '.'>/)
BUILD_DIR = build/$(subst :,.,$(FQBN_$*))

# Sketch that sends test screens to the display, and its export directory
SENDER = examples/ssd1306-sender
SENDER_BUILD_DIR = $(SENDER)/build/$(subst :,.,$(FQBN_$*))

# Serial port for upload (default: /dev/ttyACM0)
UPLOAD_PORT ?= /dev/ttyACM0

# Upload <directory> to the board: $(call upload_arduino,<fqbn>,<board options>,<directory>)
define upload_arduino
$(ARDUINO_CLI) upload --fqbn $(1) --board-options $(2) --port $(UPLOAD_PORT) --input-dir $(3) .
endef

# Tests run on the PC
TEST_CXX ?= g++
TEST_CXXFLAGS = -std=c++17 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined
TESTS = jpeg ssd1306

.PHONY: all install tools/install core/install lib/install $(addprefix build/,$(BOARDS)) $(addprefix upload/,$(BOARDS)) $(addprefix sender/build/,$(BOARDS)) $(addprefix sender/upload/,$(BOARDS)) test $(addprefix test/,$(TESTS)) compose/up compose/down clean

# Default target
all: $(addprefix build/,$(BOARDS)) $(addprefix sender/build/,$(BOARDS))

# Install the required tools, the core platforms and the libraries
install: tools/install core/install lib/install

# Install required tools
tools/install:
	@echo "Installing required tools..."
	mise install || { echo "Failed to install required tools"; exit 1; }

# Install the core platforms
core/install:
ifeq ($(strip $(CORES)),)
	@echo "No cores defined. Skipping core/install."
else
	$(ARDUINO_CLI) core update-index
	$(ARDUINO_CLI) core install $(CORES)
endif

# Install the libraries
lib/install:
ifeq ($(strip $(LIBS)),)
	@echo "No libraries defined. Skipping lib/install."
else
	$(ARDUINO_CLI) lib update-index
	$(ARDUINO_CLI) lib install $(LIBS)
endif

# Build the sketch and export the binaries into $(BUILD_DIR)
$(addprefix build/,$(BOARDS)): build/%:
	$(ARDUINO_CLI) compile --fqbn $(FQBN_$*) --board-options $(BOARD_OPTIONS) --export-binaries .

# Upload $(BUILD_DIR) to the board
$(addprefix upload/,$(BOARDS)): upload/%:
	$(call upload_arduino,$(FQBN_$*),$(BOARD_OPTIONS),$(BUILD_DIR))

# Build the sender and export the binaries into $(SENDER_BUILD_DIR)
$(addprefix sender/build/,$(BOARDS)): sender/build/%:
	$(ARDUINO_CLI) compile --fqbn $(FQBN_$*) --board-options $(BOARD_OPTIONS) --export-binaries $(SENDER)

# Upload $(SENDER_BUILD_DIR) to the board
$(addprefix sender/upload/,$(BOARDS)): sender/upload/%:
	$(call upload_arduino,$(FQBN_$*),$(BOARD_OPTIONS),$(SENDER_BUILD_DIR))

# Run the tests on the PC (test/<name>_test.cpp tests src/<name>/<name>.cpp)
test: $(addprefix test/,$(TESTS))

$(addprefix test/,$(TESTS)): test/%:
	mkdir -p build/test
	$(TEST_CXX) $(TEST_CXXFLAGS) -o build/test/$*_test test/$*_test.cpp src/$*/$*.cpp
	./build/test/$*_test

# Start the containers serving the web page (http://localhost:8080/) and the Playwright MCP server
compose/up:
	docker compose up -d

# Stop and remove the containers
compose/down:
	docker compose down

# Remove build outputs and installed libraries
clean:
	rm -rf build $(SENDER)/build .arduino
