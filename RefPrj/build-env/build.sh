#!/usr/bin/env bash
# Build script for OSTC4 Firmware + RTE + FontPack using CMake + arm-none-eabi-gcc
# Usage: ./build.sh [Debug|Release] [clean] [firmware|rte|fontpack|all]
set -euo pipefail

BUILD_TYPE="${1:-Debug}"
TARGET_FILTER="${2:-all}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build/${BUILD_TYPE,,}"

if [[ "${2:-}" == "clean" || "${3:-}" == "clean" ]]; then
    echo "Cleaning ${BUILD_DIR}"
    rm -rf "${BUILD_DIR}"
fi

# Stale CMake cache from a different path (e.g. host vs container) must be removed
if [[ -f "${BUILD_DIR}/CMakeCache.txt" ]] && \
   ! grep -q "CMAKE_HOME_DIRECTORY:INTERNAL=${SCRIPT_DIR}" "${BUILD_DIR}/CMakeCache.txt" 2>/dev/null; then
    echo "Removing stale CMake cache (created for a different source path)"
    rm -rf "${BUILD_DIR}"
fi

echo "Configuring ${BUILD_TYPE} build..."
# Workaround: auf manchen Hosts ist cmake durch fremde LD_LIBRARY_PATH
# (z.B. VS Code Server) kaputt — System-libstdc++ voranstellen falls nötig
if ! cmake --version >/dev/null 2>&1; then
    export LD_LIBRARY_PATH="/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_TOOLCHAIN_FILE="${SCRIPT_DIR}/cmake/arm-none-eabi-gcc.cmake" \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"

echo "Building..."
if [[ "${TARGET_FILTER}" == "firmware" ]]; then
    cmake --build "${BUILD_DIR}" --parallel "$(nproc)" --target OSTC4_Firmware.elf
elif [[ "${TARGET_FILTER}" == "rte" ]]; then
    cmake --build "${BUILD_DIR}" --parallel "$(nproc)" --target OSTC4_RTE.elf
elif [[ "${TARGET_FILTER}" == "fontpack" ]]; then
    cmake --build "${BUILD_DIR}" --parallel "$(nproc)" --target OSTC4_FontPack.elf
else
    cmake --build "${BUILD_DIR}" --parallel "$(nproc)"
fi

echo ""
echo "Build complete. Artifacts in ${BUILD_DIR}:"
ls -lh "${BUILD_DIR}"/OSTC4_Firmware.elf "${BUILD_DIR}"/OSTC4_Firmware.bin \
      "${BUILD_DIR}"/OSTC4_RTE.elf "${BUILD_DIR}"/OSTC4_RTE.bin \
      "${BUILD_DIR}"/OSTC4_FontPack.elf "${BUILD_DIR}"/OSTC4_FontPack.bin 2>/dev/null || true
