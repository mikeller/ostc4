# OSTC4/5 — Build Environment (Firmware + RTE)

## Projects

| Target | MCU | Board | Linker Script | Sources |
|---|---|---|---|---|
| `OSTC4_Firmware.elf` | STM32F429IITx | OSTC_Discovery | `Common/CPU1-F429.ld` | `Discovery/`, `Common/`, FontPack |
| `OSTC4_RTE.elf` | STM32F411RETx | OSTC4_RTE2 | `Small_CPU/CPU2-RTE.ld` | `Small_CPU/`, `Common/` |


## Dev Container

### Prerequisites
- Docker installed
- VS Code with "Dev Containers" extension (or compatible client)

### Usage
1. Open the project in VS Code (root: `ostc/`)
2. Run "Reopen in Container" (Ctrl+Shift+P → "Dev Containers: Reopen in Container")
3. The container automatically installs:
   - `gcc-arm-none-eabi` (ARM GCC toolchain)
   - `binutils-arm-none-eabi` (objcopy, size, objdump)
   - `libnewlib-dev` / `libnewlib-arm-none-eabi` (C library headers + libs)
   - `gdb-multiarch` (debugging)
   - `openocd`
   - `mercurial` (provides the `hg` command)
   - `cmake`, `ninja-build`, `make`

---

## CMake Build

### Manual Build
```bash
# Debug
cmake -S . -B build/debug \
    -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi-gcc.cmake \
    -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --parallel

# Release
cmake -S . -B build/release \
    -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi-gcc.cmake \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --parallel
```

### Build Script
```bash
./build.sh Debug              # both targets, Debug
./build.sh Release            # both targets, Release
./build.sh Debug clean        # delete build dir first
./build.sh Debug firmware     # only OSTC4_Firmware
./build.sh Debug rte          # only OSTC4_RTE
```

### Artifacts
- `build/<type>/OSTC4_Firmware.elf` / `.bin` — main firmware (CPU1)
- `build/<type>/OSTC4_RTE.elf` / `.bin` — RTE firmware (CPU2)
- `build/<type>/*.map` — linker maps

---

## Files

| File | Purpose |
|---|---|
| `.devcontainer/Dockerfile` | Dev container image with ARM toolchain |
| `.devcontainer/devcontainer.json` | Dev container configuration |
| `cmake/arm-none-eabi-gcc.cmake` | CMake toolchain file |
| `CMakeLists.txt` | Main CMake configuration |
| `build.sh` | Build helper script |
| `flash.sh` | Flash helper script (ST-Link V2 / OpenOCD) |

---

## GUI Debugging in VS Code (Cortex-Debug + ST-Link V2)

### Prerequisites (already configured)

| Component | Status |
|---|---|
| `marus25.cortex-debug` extension | in `.devcontainer/devcontainer.json` |
| `gdb-multiarch` | in `.devcontainer/Dockerfile` |
| OpenOCD (GDB server) | in `.devcontainer/Dockerfile` |
| Debug build with `-g3` | `./build.sh Debug` |

### Note: USB/ST-Link in WSL2

USB/ST-Link passthrough is disabled by default. To enable it, add the
`runArgs` and `mounts` entries shown in `README.md` under "USB / ST-Link hosts"
to `.devcontainer/devcontainer.json`. The wildcard device rule allows changing
bus/device numbers after a usbipd re-attach.
**Important:** `runArgs` only take effect at container **creation** — after
changes always run `Dev Containers: Rebuild Container` (not just Reopen).

**Prerequisite in WSL2:** the mount source must exist:
```bash
sudo mkdir -p /dev/bus/usb   # one-time, in the WSL2 distro
```

**Pass ST-Link through to WSL permanently (Windows, scheduled task):**
`C:\Tools\attach-stlink.ps1`:
```powershell
$d = usbipd list | Select-String "0483:3748"
if ($d) { usbipd attach --wsl --busid (($d -split "\s+")[2]) }
```
Register a task at logon with 60 s repetition (idempotent — "already attached"
is not an error). If the ST-Link is not plugged in at startup, the task does
nothing and retries every minute, so late-attached devices are picked up too.

### Starting

1. Connect ST-Link V2 via USB (attach to WSL via usbipd, see above)
2. Run `./build.sh Debug` (builds both debug targets with `-g3`)
3. In VS Code: Run → "Debug Firmware (CPU1/STM32F429) via ST-Link" or "Debug RTE (CPU2/STM32F411) via ST-Link"
4. Set breakpoints, press F5

### Available Debug Configurations (`.vscode/launch.json`)

| Name | Purpose |
|---|---|
| Debug Firmware (CPU1) — OpenOCD in WSL | connect to OpenOCD running in WSL (`host.docker.internal:3333`) |
| Debug Firmware (CPU1/STM32F429) via ST-Link | launch with in-container OpenOCD, stop at `main` |
| Debug RTE (CPU2/STM32F411) via ST-Link | launch with in-container OpenOCD, stop at `main` |
| Attach Firmware (CPU1) via ST-Link | attach to running firmware |
| Attach RTE (CPU2) via ST-Link | attach to running RTE |

### Manual Debugging (without VS Code)

```bash
# Terminal 1: start OpenOCD GDB server (in WSL, where the ST-Link is visible)
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg

# Terminal 2: connect GDB (from the container)
arm-none-eabi-gdb build/debug/OSTC4_Firmware.elf
(gdb) target remote host.docker.internal:3333
(gdb) load
(gdb) break main
(gdb) continue
```

## Flashing via ST-Link V2 (OpenOCD)

Prerequisites: ST-Link V2 connected via USB (in WSL2 via usbipd, see GUI
debugging note), OpenOCD installed.

```bash
./flash.sh firmware Release    # CPU1 firmware to 0x08040000 (NOT 0x08000000 — that's the bootloader!)
./flash.sh rte Release         # CPU2 RTE firmware to 0x08000000
./flash.sh fonts Release       # fonts/upper region to 0x08132000 (independent of firmware)
./flash.sh bootloader <bin>    # CPU1 bootloader to 0x08000000
./flash.sh erase               # erase only firmware sectors (0x08040000+, sectors 6-23) — bootloader safe
./flash.sh erase-all           # erase ENTIRE flash including bootloader (destructive!)
```

### Flash Addresses (from the linker scripts)

| Region | Address | CPU |
|---|---|---|
| Bootloader | 0x08000000 | CPU1 (STM32F429) |
| Firmware | **0x08040000** | CPU1 |
| Lower Fonts | 0x080A0000 | CPU1 |
| Upper Fonts/Images | 0x08132000 | CPU1 |
| Font Directory | 0x081DEF00 | CPU1 |
| RTE Firmware | 0x08000000 | CPU2 (STM32F411) |

## Known Limitations / Design Decisions

