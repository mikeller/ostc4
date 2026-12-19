# CMake toolchain file for STM32F429IITx (ARM Cortex-M4F)
# Used with: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi-gcc.cmake ..

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

# ARM GCC toolchain prefix
set(TOOLCHAIN_PREFIX arm-none-eabi-)

# Compilers and tools
set(CMAKE_C_COMPILER ${TOOLCHAIN_PREFIX}gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_PREFIX}g++)
set(CMAKE_ASM_COMPILER ${TOOLCHAIN_PREFIX}gcc)
set(CMAKE_OBJCOPY ${TOOLCHAIN_PREFIX}objcopy CACHE FILEPATH "")
set(CMAKE_OBJDUMP ${TOOLCHAIN_PREFIX}objdump CACHE FILEPATH "")
set(CMAKE_SIZE ${TOOLCHAIN_PREFIX}size CACHE FILEPATH "")
set(CMAKE_DEBUGGER ${TOOLCHAIN_PREFIX}gdb CACHE FILEPATH "")

# MCU-specific flags: STM32F429IITx = Cortex-M4F with fpv4-sp-d16, hard float ABI
set(MCU_FLAGS "-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb")

# Compiler flags
set(CMAKE_C_FLAGS_INIT   "${MCU_FLAGS} -ffunction-sections -fdata-sections -Wall")
set(CMAKE_CXX_FLAGS_INIT "${MCU_FLAGS} -ffunction-sections -fdata-sections -Wall -fno-exceptions -fno-rtti")
set(CMAKE_ASM_FLAGS_INIT "${MCU_FLAGS} -x assembler-with-cpp")

# Linker flags
# Note: the -T linker script is set per-target in CMakeLists.txt (Firmware uses
# CPU1-F429.ld, RTE uses CPU2-RTE.ld). -lm is added via target_link_libraries().
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "${MCU_FLAGS} -Wl,--gc-sections -Wl,-Map=${CMAKE_PROJECT_NAME}.map"
)

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
