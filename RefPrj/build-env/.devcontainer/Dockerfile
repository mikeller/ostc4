# Dev Container for OSTC4 Firmware (STM32F429IITx)
# Based on Debian with ARM GNU Toolchain, CMake, and build tools
FROM debian:bookworm-slim

ENV DEBIAN_FRONTEND=noninteractive

# Install base tools and ARM cross-compilation toolchain
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates \
    curl \
    gnupg \
    lsb-release \
    wget \
    # Build essentials
    build-essential \
    cmake \
    ninja-build \
    make \
    git \
    # ARM Cortex-M toolchain (arm-none-eabi-gcc, objcopy, size, gdb)
    gcc-arm-none-eabi \
    binutils-arm-none-eabi \
    libnewlib-dev \
    libnewlib-arm-none-eabi \
    gdb-multiarch \
    # Additional utilities
    file \
    nano \
    less \
    # Flashing / debugging via ST-Link V2
    openocd \
    usbutils \
    libusb-1.0-0 \
    # Mercurial (Repo ist hg-basiert)
    mercurial \
    && rm -rf /var/lib/apt/lists/*

# Verify toolchain installation
RUN arm-none-eabi-gcc --version \
    && arm-none-eabi-objcopy --version \
    && arm-none-eabi-size --version \
    && cmake --version

# Workspace wird vom Dev Container CLI automatisch gemountet (Default: /workspaces/<folder-name>)
# WORKDIR nicht hardcoden — der CLI setzt den korrekten Pfad.
