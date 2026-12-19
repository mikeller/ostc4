# OSTC4 Build Environment (Dev Container + CMake + VS Code)

Copy this configuration into the root of an ostc4 checkout
(where `Discovery/`, `Common/`, `Small_CPU/`, `FontPack/` live):

```bash
# copy from RefPrj/build-env/ into the repo root:
cp -r RefPrj/build-env/.devcontainer .
cp -r RefPrj/build-env/.vscode .
cp -r RefPrj/build-env/cmake .
cp RefPrj/build-env/CMakeLists.txt RefPrj/build-env/build.sh RefPrj/build-env/flash.sh RefPrj/build-env/BUILD.md RefPrj/build-env/.hgignore .
chmod +x build.sh flash.sh
```

## Contents

| Path | Purpose |
|---|---|
| `.devcontainer/` | Dev container (arm-none-eabi-gcc, cmake, openocd, gdb-multiarch, hg, USB passthrough via `--device-cgroup-rule c 189:* rwm`) |
| `.vscode/` | VS Code config: launch.json (Cortex-Debug), tasks.json (build/flash), settings.json (gdbPath) |
| `cmake/arm-none-eabi-gcc.cmake` | CMake toolchain file (Cortex-M4F, hard-float) |
| `CMakeLists.txt` | Build for OSTC4_Firmware.elf (CPU1) + OSTC4_RTE.elf (CPU2) |
| `build.sh` | Build script: `./build.sh [Debug|Release] [clean|firmware|rte|all]` |
| `flash.sh` | Flash script (ST-Link V2 / OpenOCD): `./flash.sh {firmware|rte|fonts|bootloader|erase|erase-all}` |
| `.hgignore` | ignores build/ |
| `BUILD.md` | Docs: build, flashing, debugging, WSL2/usbipd |

## Quick Start

```bash
./build.sh Debug          # build both targets
./flash.sh firmware Debug  # flash CPU1 (from 0x08040000)
# Debugging: VS Code F5 → "Debug Firmware (CPU1) — OpenOCD in WSL"
```

WSL2 prerequisites: pass the ST-Link through to WSL via usbipd (scheduled task
on Windows, see BUILD.md), then `Dev Containers: Rebuild Container`.
