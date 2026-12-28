# Command line settings

# Don't build the firmware by setting NO_FIRMWARE

# For the 'install' target: one of firmware, rte, fontpack, rteonly, fontpackonly, all
BUILD_TARGET := firmware
MODEL := "OSTC 4"
DEVICE := /dev/rfcomm0
FORCE :=

SCRIPT_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

# Optional developer-specific settings. For example, local.mk can contain:
# DEVICE := AA:BB:CC:DD:EE:FF
-include $(SCRIPT_DIR)/local.mk

BUILD_DIR ?= $(SCRIPT_DIR)
export BUILD_DIR

FIRMWARE_INSTALLER := subsurface-downloader

NUM_CORES := $(shell \
  command -v nproc >/dev/null 2>&1 && nproc || \
  getconf _NPROCESSORS_ONLN 2>/dev/null || \
  sysctl -n hw.ncpu 2>/dev/null || echo 1)

MAKEFLAGS += j$(NUM_CORES)
# Default target

firmware: firmware_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-rte --no-fonts

ifdef NO_FIRMWARE

fontpack: fontpack_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-rte --no-firmware

rte: rte_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-fonts --no-firmware

bootloader: bootloader_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-rte --no-fonts --do-bootloader --no-firmware

else

fontpack: firmware_binary fontpack_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-rte

rte: firmware_binary rte_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-fonts

bootloader: firmware_binary bootloader_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-rte --no-fonts --do-bootloader

endif

# Packages that contain only the RTE or only the fontpack, without the firmware
fontpackonly: fontpack_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-rte --no-firmware --only

rteonly: rte_binary packer
	ostc4pack/create_full_update_bin.sh --version --no-fonts --no-firmware --only

all: firmware_binary fontpack_binary rte_binary packer
	ostc4pack/create_full_update_bin.sh --version

fontpack_library: arm_tools_install
	$(MAKE) -C RefPrj/FontPack/Library -f Makefile

firmware_binary: arm_tools_install fontpack_library
	$(MAKE) -C RefPrj/Firmware/Release -f Makefile

fontpack_binary: arm_tools_install fontpack_library
	$(MAKE) -C RefPrj/FontPack/Release -f Makefile

rte_binary: arm_tools_install fontpack_library
	$(MAKE) -C RefPrj/RTE/Release -f Makefile

bootloader_binary: arm_tools_install
	$(MAKE) -C RefPrj/BootLoader/Release -f Makefile

print_version:
	@ostc4pack/create_full_update_bin.sh --version --no-date --print-version-only

install: $(BUILD_TARGET)
	$(eval VERSION := $(shell ostc4pack/create_full_update_bin.sh --version --no-date --print-version-only))
	$(eval DATE := $(shell date +%Y%m%d))
	$(eval FILENAME := "Release/OSTC4update_$(BUILD_TARGET)_$(VERSION)_$(DATE).bin")
	$(FIRMWARE_INSTALLER) --update-firmware --dc-vendor="Heinrichs Weikamp" --dc-product=$(MODEL) --device=$(DEVICE) $(if $(FORCE),--force-update-firmware) --firmware-file=$(FILENAME)

packer:
	$(MAKE) -C ostc4pack/src

packer_clean:
	$(MAKE) -C ostc4pack/src clean

clean:
	$(MAKE) -C RefPrj/Firmware/Release -f Makefile clean
	$(MAKE) -C RefPrj/FontPack/Library -f Makefile clean
	$(MAKE) -C RefPrj/FontPack/Release -f Makefile clean
	$(MAKE) -C RefPrj/RTE/Release -f Makefile clean
	$(MAKE) -C RefPrj/BootLoader/Release -f Makefile clean
	$(RM) -f Release/OSTC4_Firmware*.bin Release/OSTC4_FontPack*.bin Release/OSTC4_RTE*.bin Release/OSTC4_BootLoader*.bin

distclean:: clean packer_clean
	$(RM) -f Release/OSTC4update_*.bin

test:
	$(MAKE) -C tests/state_ids
	$(MAKE) -C tests/menu_lines
	$(MAKE) -C tests/ascent_guide
	$(MAKE) -C tests/air_break
	$(MAKE) -C tests/air_break_dive
	$(MAKE) -C tests/air_break_ui

include arm_build_tools.mk

.PHONY: firmware fontpack rte fontpackonly rteonly bootloader fontpack_library firmware_binary fontpack_binary rte_binary bootloader_binary all install clean print_version packer packer_clean distclean test
