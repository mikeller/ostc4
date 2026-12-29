cmake_minimum_required(VERSION 3.22)

# Projects: OSTC4_Firmware (CPU1/STM32F429) + OSTC4_RTE (CPU2/STM32F411)
#           + OSTC4_FontPack (upper font region, CPU1/STM32F429)
project(OSTC4 C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
# Use GNU extensions (matches Eclipse "gnu.c.compiler.dialect.default")
set(CMAKE_C_EXTENSIONS ON)

# ---------------------------------------------------------------------------
# Build type (Debug / Release) — maps to Eclipse configurations
# ---------------------------------------------------------------------------
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build type" FORCE)
endif()
set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release")

# ---------------------------------------------------------------------------
# Shared include paths (Common for both CPUs)
# ---------------------------------------------------------------------------
set(COMMON_INCLUDE_DIRS
    ${CMAKE_SOURCE_DIR}/Common/Inc
    ${CMAKE_SOURCE_DIR}/Common/Drivers/CMSIS/Include
    ${CMAKE_SOURCE_DIR}/Common/Drivers/STM32F4xx/Include
    ${CMAKE_SOURCE_DIR}/Common/Drivers/STM32F4xx_HAL_Driver/Inc
    ${CMAKE_SOURCE_DIR}/Common/Drivers/STM32F4xx_HAL_Driver/Inc/Legacy
)

# ---------------------------------------------------------------------------
# Shared source collection
# ---------------------------------------------------------------------------

# --- Common application sources (syscalls, calc_crush, decom) ---
file(GLOB COMMON_APP_SOURCES
    "${CMAKE_SOURCE_DIR}/Common/Src/*.c"
    "${CMAKE_SOURCE_DIR}/Common/Drivers/Src/*.c"
)

# --- HAL Driver sources (exclude template files per .cproject) ---
file(GLOB HAL_SOURCES
    "${CMAKE_SOURCE_DIR}/Common/Drivers/STM32F4xx_HAL_Driver/Src/*.c"
)
list(FILTER HAL_SOURCES EXCLUDE REGEX ".*_template\\.c$")

# Shared optimization flags
# -fcommon: RTE headers define globals in headers (pre-C11 style); GCC 10+
# defaults to -fno-common which causes "multiple definition" link errors.
set(OPT_FLAGS
    -fcommon
    $<$<CONFIG:Debug>:-Os -g3>
    $<$<CONFIG:Release>:-Os>
)

# ===========================================================================
# Target 1: OSTC4_Firmware — CPU1 (STM32F429IITx, Discovery board)
# ===========================================================================

set(FW_DEFINES
    STM32
    STM32F4
    STM32F429xx
    STM32F429IITx
    INCLUDE_FONTS_BINARY
)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    list(APPEND FW_DEFINES DEBUG)
endif()

set(FW_INCLUDE_DIRS
    ${COMMON_INCLUDE_DIRS}
    ${CMAKE_SOURCE_DIR}/Discovery/Inc
    ${CMAKE_SOURCE_DIR}/Discovery/Inc/Fonts
)

# --- Discovery application sources ---
file(GLOB_RECURSE DISCOVERY_SOURCES
    "${CMAKE_SOURCE_DIR}/Discovery/Src/*.c"
    "${CMAKE_SOURCE_DIR}/Discovery/Src/*.s"
)

# --- FontPack static library ---
file(GLOB FONTPACK_SOURCES
    "${CMAKE_SOURCE_DIR}/FontPack/*.c"
)

add_library(OSTC4_FontPack STATIC ${FONTPACK_SOURCES})
target_include_directories(OSTC4_FontPack PRIVATE ${FW_INCLUDE_DIRS})
target_compile_definitions(OSTC4_FontPack PRIVATE ${FW_DEFINES})
target_compile_options(OSTC4_FontPack PRIVATE ${OPT_FLAGS})

add_executable(OSTC4_Firmware.elf
    ${DISCOVERY_SOURCES}
    ${COMMON_APP_SOURCES}
    ${HAL_SOURCES}
    "${CMAKE_SOURCE_DIR}/OtherSources/firmwareEraseProgram.c"
)

target_include_directories(OSTC4_Firmware.elf PRIVATE ${FW_INCLUDE_DIRS})
target_compile_definitions(OSTC4_Firmware.elf PRIVATE ${FW_DEFINES})
target_compile_options(OSTC4_Firmware.elf PRIVATE ${OPT_FLAGS})

# Firmware: -nodefaultlibs + custom linker script + FontPack + libm
target_link_options(OSTC4_Firmware.elf PRIVATE
    -T${CMAKE_SOURCE_DIR}/Common/CPU1-F429.ld
    -nodefaultlibs
    -Wl,--gc-sections
    -u _printf_float
    -Wl,-Map=$<TARGET_FILE_BASE_NAME:OSTC4_Firmware.elf>.map
)
target_link_libraries(OSTC4_Firmware.elf PRIVATE OSTC4_FontPack m)

# Post-build: strip .upper* sections, generate .bin, print size
# Flags must be a CMake list (unquoted set) so each flag reaches objcopy as its own argument
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(FW_OBJCOPY_FLAGS -R .upper* -R .font_firmware_data)
else()
    set(FW_OBJCOPY_FLAGS -R .upper*)
endif()

add_custom_command(TARGET OSTC4_Firmware.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} ${FW_OBJCOPY_FLAGS} -O binary
            $<TARGET_FILE:OSTC4_Firmware.elf>
            OSTC4_Firmware.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:OSTC4_Firmware.elf>
    COMMENT "FW: Generating binary and printing size"
    VERBATIM
)

# ===========================================================================
# Target 2: OSTC4_RTE — CPU2 (STM32F411RETx, RTE board / Small_CPU)
# ===========================================================================

set(RTE_DEFINES
    STM32
    STM32F4
    STM32F411xE
)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    list(APPEND RTE_DEFINES DEBUG)
endif()

set(RTE_INCLUDE_DIRS
    ${COMMON_INCLUDE_DIRS}
    ${CMAKE_SOURCE_DIR}/Small_CPU/Inc
    ${CMAKE_SOURCE_DIR}/Discovery/Inc
)

# --- Small_CPU application sources ---
file(GLOB_RECURSE SMALL_CPU_SOURCES
    "${CMAKE_SOURCE_DIR}/Small_CPU/Src/*.c"
    "${CMAKE_SOURCE_DIR}/Small_CPU/Src/*.S"
)

add_executable(OSTC4_RTE.elf
    ${SMALL_CPU_SOURCES}
    ${COMMON_APP_SOURCES}
    ${HAL_SOURCES}
)

target_include_directories(OSTC4_RTE.elf PRIVATE ${RTE_INCLUDE_DIRS})
target_compile_definitions(OSTC4_RTE.elf PRIVATE ${RTE_DEFINES})
target_compile_options(OSTC4_RTE.elf PRIVATE ${OPT_FLAGS})

# RTE: normal libc linking (nodefaultlibs=false per .cproject), custom linker script
target_link_options(OSTC4_RTE.elf PRIVATE
    -T${CMAKE_SOURCE_DIR}/Small_CPU/CPU2-RTE.ld
    -Wl,--gc-sections
    -Wl,-Map=$<TARGET_FILE_BASE_NAME:OSTC4_RTE.elf>.map
)
# RTE uses default libs (libc, libm, libgcc) — no -nodefaultlibs
target_link_libraries(OSTC4_RTE.elf PRIVATE m)

# Post-build: plain binary conversion, print size (per RTE .cproject)
add_custom_command(TARGET OSTC4_RTE.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary
            $<TARGET_FILE:OSTC4_RTE.elf>
            OSTC4_RTE.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:OSTC4_RTE.elf>
    COMMENT "RTE: Generating binary and printing size"
    VERBATIM
)

# ===========================================================================
# Target 3: OSTC4_FontPack — upper font region (CPU1/STM32F429IITx)
# Mirrors the Eclipse FontPack project (RefPrj/FontPack/.cproject):
# - BUILD_LIBRARY makes base_upperRegion.c include the font/image headers
#   whose data lands in the .upper* sections (UPPER region at 0x08132000)
# - Debug config defines DEBUG and includes the startup file (runnable
#   font-check image with main()); Release omits both (no main() then),
#   matching the Eclipse source entries that exclude the startup folder
# - Post-build extracts ONLY the upper region sections into the .bin
#   (.font_firmware_data at 0x08132000 + .upper*), which is flashed at
#   the UPPER region base 0x08132000 (see flash.sh fontpack)
# - No garbage collection (Eclipse FontPack Release has gc-sections disabled):
#   unreferenced font sections must survive so the .bin contains the complete
#   upper region. --no-gc-sections overrides the global --gc-sections that
#   cmake/arm-none-eabi-gcc.cmake sets via CMAKE_EXE_LINKER_FLAGS_INIT.
# - Release additionally uses -nostartfiles (see above).
# ===========================================================================

set(FONTPACK_EXE_SOURCES
    "${CMAKE_SOURCE_DIR}/FontPack/base_upperRegion.c"
    "${CMAKE_SOURCE_DIR}/Discovery/Src/system_stm32f4xx_special_plus_256k.c"
    "${CMAKE_SOURCE_DIR}/Common/Drivers/Src/syscalls.c"
)
set(FONTPACK_LINK_OPTIONS
    -T${CMAKE_SOURCE_DIR}/Common/CPU1-F429.ld
    -nodefaultlibs
    -u _printf_float
    -Wl,--no-gc-sections
    -Wl,-Map=$<TARGET_FILE_BASE_NAME:OSTC4_FontPack.elf>.map
)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    # Eclipse Debug config: startup file included, DEBUG defined -> runnable
    # font-check image with main(); crt0/crti stay in the link (_init for
    # __libc_init_array, which the startup file calls)
    list(APPEND FONTPACK_EXE_SOURCES "${CMAKE_SOURCE_DIR}/Discovery/Src/startup_stm32f429xx.s")
else()
    # Eclipse Release config: no startup file, no DEBUG -> no main(); keep
    # libgloss crt0.o out of the link, it would demand a main() symbol
    list(APPEND FONTPACK_LINK_OPTIONS -nostartfiles)
endif()

add_executable(OSTC4_FontPack.elf ${FONTPACK_EXE_SOURCES})

target_include_directories(OSTC4_FontPack.elf PRIVATE ${FW_INCLUDE_DIRS})
target_compile_definitions(OSTC4_FontPack.elf PRIVATE ${FW_DEFINES} BUILD_LIBRARY)
target_compile_options(OSTC4_FontPack.elf PRIVATE ${OPT_FLAGS})

target_link_options(OSTC4_FontPack.elf PRIVATE ${FONTPACK_LINK_OPTIONS})
target_link_libraries(OSTC4_FontPack.elf PRIVATE m)

# Post-build per Eclipse FontPack .cproject: objcopy -j.font_firmware_data -j .upper*
add_custom_command(TARGET OSTC4_FontPack.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -j .font_firmware_data -j .upper* -O binary
            $<TARGET_FILE:OSTC4_FontPack.elf>
            OSTC4_FontPack.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:OSTC4_FontPack.elf>
    COMMENT "FontPack: Generating upper-region binary and printing size"
    VERBATIM
)
