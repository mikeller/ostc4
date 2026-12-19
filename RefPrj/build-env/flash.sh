#!/usr/bin/env bash
# Flash OSTC4 binaries via ST-Link V2 using OpenOCD
# Usage:
#   ./flash.sh firmware [Debug|Release]   Flash main firmware (CPU1) to 0x08040000
#   ./flash.sh rte [Debug|Release]        Flash RTE firmware (CPU2) to 0x08000000
#   ./flash.sh fonts [Debug|Release]      Flash font/upper region to 0x08132000
#   ./flash.sh bootloader <file.bin>      Flash bootloader to 0x08000000 (CPU1 only!)
#   ./flash.sh erase                      Mass-erase flash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WHAT="${1:-}"
BUILD_TYPE="${2:-Release}"
BUILD_DIR="${SCRIPT_DIR}/build/${BUILD_TYPE,,}"

# Flash base addresses (from linker scripts — must match!)
ADDR_FIRMWARE=0x08040000   # CPU1 main firmware (ROM region, bootloader at 0x08000000)
ADDR_RTE=0x08000000        # CPU2 RTE firmware (full flash start)
ADDR_FONTS=0x08132000      # UPPER region (fonts/images, flashed separately)
ADDR_BOOT=0x08000000       # CPU1 bootloader

flash_bin() {
    local bin="$1" addr="$2" label="$3"
    if [[ ! -f "${bin}" ]]; then
        echo "ERROR: ${bin} not found. Build first: ./build.sh ${BUILD_TYPE}" >&2
        exit 1
    fi
    echo "Flashing ${label}: ${bin} -> ${addr}"
    openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
        -c "program \"${bin}\" verify reset exit ${addr}" 2>&1 | grep -E "wrote|verify|shutdown|Error|error" || true
}

case "${WHAT}" in
    firmware)
        flash_bin "${BUILD_DIR}/OSTC4_Firmware.bin" "${ADDR_FIRMWARE}" "Firmware (CPU1)"
        ;;
    rte)
        flash_bin "${BUILD_DIR}/OSTC4_RTE.bin" "${ADDR_RTE}" "RTE (CPU2)"
        ;;
    fonts)
        # Font/upper region: strip everything below UPPER from the firmware bin
        # The .upper* sections start at 0x08132000; objcopy already removed them
        # from the .bin in Release, so we need the full ELF here.
        ELF="${BUILD_DIR}/OSTC4_Firmware.elf"
        if [[ ! -f "${ELF}" ]]; then
            echo "ERROR: ${ELF} not found" >&2; exit 1
        fi
        echo "Extracting upper region (fonts) from ${ELF} -> ${ADDR_FONTS}"
        TMPBIN="$(mktemp --suffix=.bin)"
        arm-none-eabi-objcopy -O binary \
            --only-section=.upper_fonts --only-section=.upper_directory \
            --only-section=.font_firmware_data \
            "${ELF}" "${TMPBIN}" 2>/dev/null || \
        arm-none-eabi-objcopy -O binary --set-start=0x08132000 "${ELF}" "${TMPBIN}"
        flash_bin "${TMPBIN}" "${ADDR_FONTS}" "Fonts/Upper region"
        rm -f "${TMPBIN}"
        ;;
    bootloader)
        BIN="${3:-}"
        [[ -z "${BIN}" ]] && { echo "Usage: ./flash.sh bootloader <file.bin>" >&2; exit 1; }
        flash_bin "${BIN}" "${ADDR_BOOT}" "Bootloader (CPU1)"
        ;;
    erase)
        # Nur Firmware-Sektoren ab 0x08040000 löschen (Sektoren 6-23),
        # Bootloader in Sektoren 0-5 (0x08000000-0x0803FFFF) bleibt erhalten
        echo "Erasing firmware sectors 6-23 (0x08040000+) via ST-Link..."
        openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
            -c "init; reset halt; stm32f4x erase_sector 0 6 23; exit" 2>&1 | grep -E "erased|shutdown|Error" || true
        ;;
    erase-all)
        echo "WARNING: Mass-erasing ENTIRE flash (including bootloader!) via ST-Link..."
        openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
            -c "init; reset halt; stm32f4x mass_erase 0; exit" 2>&1 | grep -E "erased|shutdown|Error" || true
        ;;
    *)
        echo "Usage: $0 {firmware|rte|fonts|bootloader|erase|erase-all} [Debug|Release] [file.bin]"
        echo ""
        echo "  firmware   Flash CPU1 main firmware to ${ADDR_FIRMWARE}"
        echo "  rte        Flash CPU2 RTE firmware to ${ADDR_RTE}"
        echo "  fonts      Flash font/upper region to ${ADDR_FONTS}"
        echo "  bootloader Flash CPU1 bootloader to ${ADDR_BOOT} (needs .bin path)"
        echo "  erase      Erase only firmware sectors (0x08040000+, sectors 6-23) — bootloader safe"
        echo "  erase-all  Mass-erase ENTIRE flash including bootloader (destructive!)"
        exit 1
        ;;
esac

echo "Done."
