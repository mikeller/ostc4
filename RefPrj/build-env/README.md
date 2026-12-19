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

The copy commands install the template into a checkout; they do not update an
existing copy automatically. After changing the template, compare or re-copy the
files into existing checkouts.

## Template customization

The default container user is `developer` with UID/GID `1000`. On Linux, Dev
Containers maps this user to the local host user automatically through
`updateRemoteUserUID`. For manual image builds or clients without automatic UID
mapping, adjust `.devcontainer/devcontainer.json` after copying:

- Set `build.args.USER_UID` and `build.args.USER_GID` to the host values from
  `id -u` and `id -g`.
- If changing `build.args.USERNAME`, set `remoteUser` to the same name.
- Override `build.args.BASE_IMAGE` only when a different Debian base is needed.

Matching UID/GID keeps bind-mounted workspace files owned by the container user
and avoids Mercurial's `not trusting file .../.hg/hgrc` warning.

Credentials are intentionally not included. Configure Mercurial inside the
container or mount the host's `.hgrc` read-only. If you mount it, adjust the
target home directory when `USERNAME` is changed.

### USB / ST-Link hosts

USB/ST-Link passthrough is disabled by default, so the copied configuration
works unchanged on hosts without USB. To enable it, edit the copied
`.devcontainer/devcontainer.json` and set:

```json
"runArgs": [
    "--device-cgroup-rule",
    "c 189:* rwm"
],
"mounts": [
    "source=/dev/bus/usb,target=/dev/bus/usb,type=bind"
]
```

The host must provide `/dev/bus/usb` before container creation, and its udev
rules must grant the non-root container user access to the ST-Link device
nodes. Rebuild the container after changing these settings.

## Contents

| Path | Purpose |
|---|---|
| `.devcontainer/` | Dev container (arm-none-eabi-gcc, cmake, openocd, gdb-multiarch, hg, optional USB/ST-Link passthrough) |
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

USB/ST-Link is disabled by default; enable it as described above before using
`flash.sh` or hardware debugging.

WSL2 prerequisites: pass the ST-Link through to WSL via usbipd (scheduled task
on Windows, see BUILD.md), then `Dev Containers: Rebuild Container`.
