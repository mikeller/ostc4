# Dev Container template for OSTC4/5 Firmware
# Override BASE_IMAGE, USERNAME, USER_UID and USER_GID at build time if needed.
ARG BASE_IMAGE=debian:bookworm-slim
FROM ${BASE_IMAGE}

ARG USERNAME=developer
ARG USER_UID=1000
ARG USER_GID=1000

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
    # Mercurial (hg)
    mercurial \
    && rm -rf /var/lib/apt/lists/*

# Create an unprivileged user whose UID/GID can match the Docker host user.
RUN groupadd --gid "${USER_GID}" "${USERNAME}" \
    && useradd --uid "${USER_UID}" --gid "${USER_GID}" --create-home --shell /bin/bash "${USERNAME}"

# Verify toolchain installation
RUN arm-none-eabi-gcc --version \
    && arm-none-eabi-objcopy --version \
    && arm-none-eabi-size --version \
    && cmake --version

USER ${USERNAME}

# The Dev Container CLI mounts the workspace automatically (default: /workspaces/<folder-name>)
# Do not hardcode WORKDIR; the CLI sets the correct path.
