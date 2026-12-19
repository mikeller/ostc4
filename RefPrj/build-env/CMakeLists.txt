cmake_minimum_required(VERSION 3.22)

# Projects: OSTC4_Firmware (CPU1/STM32F429) + OSTC4_RTE (CPU2/STM32F411)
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
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(FW_OBJCOPY_FLAGS "-R .upper* -R .font_firmware_data")
else()
    set(FW_OBJCOPY_FLAGS "-R .upper*")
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
