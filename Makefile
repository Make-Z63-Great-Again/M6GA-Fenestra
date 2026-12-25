PYTHON ?= python3
PORT_VERSION ?= v0.3.0-alpha.1
TARGET ?= z63-c201
FIRMWARE ?= $(Z63_STOCK_EG_201)
BUILD ?= build
CARD_DIR ?= card_file
PLUGINS_DIR ?=
PLUGINS ?= safe_format shutter vorient lang_switch grid_unlock debug_bridge
SOUNDS_DIR ?=
FONT ?=
ZIP_OUT ?= $(BUILD)/M6GA-Fenestra-$(TARGET)-$(PORT_VERSION).zip

CARD_ARGS := --version "$(PORT_VERSION)" --target "$(TARGET)" --build-dir "$(BUILD)" --card-dir "$(CARD_DIR)"
ifneq ($(strip $(FIRMWARE)),)
CARD_ARGS += --firmware "$(FIRMWARE)"
endif
ifneq ($(strip $(PLUGINS_DIR)),)
CARD_ARGS += --plugins-dir "$(PLUGINS_DIR)" --plugins $(PLUGINS)
endif
ifneq ($(strip $(SOUNDS_DIR)),)
CARD_ARGS += --sounds-dir "$(SOUNDS_DIR)"
endif
ifneq ($(strip $(FONT)),)
CARD_ARGS += --font "$(FONT)"
endif

.PHONY: all boot port card release-zip sdk check test clean
all: card

boot:
	$(PYTHON) -B tools/make_card_file.py --boot-only --version "$(PORT_VERSION)" --build-dir "$(BUILD)"

port:
	$(PYTHON) -B tools/make_card_file.py --port-only $(CARD_ARGS)

card:
	$(PYTHON) -B tools/make_card_file.py $(CARD_ARGS)

release-zip:
	$(PYTHON) -B tools/make_card_file.py $(CARD_ARGS) --zip "$(ZIP_OUT)"

sdk:
	$(PYTHON) -B fenestra.py export-sdk --output "$(BUILD)/sdk" --overwrite

check:
	$(PYTHON) -B tools/check_public_export.py

test:
	$(PYTHON) -B tools/make_card_file.py --run-tests --build-dir "$(BUILD)" $(if $(strip $(FIRMWARE)),--firmware "$(FIRMWARE)")

clean:
	rm -rf "$(BUILD)" "$(CARD_DIR)"
