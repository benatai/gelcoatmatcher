FROM mcr.microsoft.com/devcontainers/base:ubuntu-24.04

ARG ZEPHYR_SDK_VERSION=0.17.4
# Espressif toolchains only: ESP32 / S2 / S3 are Xtensa, C3 / C6 / H2 are RISC-V.
ARG ZEPHYR_SDK_TOOLCHAINS="xtensa-espressif_esp32_zephyr-elf xtensa-espressif_esp32s2_zephyr-elf xtensa-espressif_esp32s3_zephyr-elf riscv64-zephyr-elf"

ENV DEBIAN_FRONTEND=noninteractive

# Zephyr host dependencies (see Zephyr "Getting Started" guide)
RUN apt-get update && apt-get install -y --no-install-recommends \
        git cmake ninja-build gperf ccache dfu-util device-tree-compiler \
        wget curl xz-utils file make gcc g++ \
        python3 python3-dev python3-pip python3-venv python3-tk \
        libsdl2-dev libmagic1 usbutils \
    && if [ "$(dpkg --print-architecture)" = "amd64" ]; then \
         apt-get install -y --no-install-recommends gcc-multilib g++-multilib; \
       fi \
    && rm -rf /var/lib/apt/lists/*

# Zephyr SDK (minimal bundle + only the toolchains we need)
RUN set -eux; \
    case "$(dpkg --print-architecture)" in \
      amd64) SDK_ARCH=x86_64 ;; \
      arm64) SDK_ARCH=aarch64 ;; \
      *) echo "unsupported arch" && exit 1 ;; \
    esac; \
    cd /opt; \
    wget -q "https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v${ZEPHYR_SDK_VERSION}/zephyr-sdk-${ZEPHYR_SDK_VERSION}_linux-${SDK_ARCH}_minimal.tar.xz"; \
    tar xf zephyr-sdk-*.tar.xz && rm zephyr-sdk-*.tar.xz; \
    cd "zephyr-sdk-${ZEPHYR_SDK_VERSION}"; \
    for tc in ${ZEPHYR_SDK_TOOLCHAINS}; do ./setup.sh -t "$tc"; done; \
    ln -s "/opt/zephyr-sdk-${ZEPHYR_SDK_VERSION}" /opt/zephyr-sdk

ENV ZEPHYR_SDK_INSTALL_DIR=/opt/zephyr-sdk

# Python venv with west; Zephyr's own requirements are installed in post-create
# once the zephyr tree has been fetched (so they match the pinned revision).
RUN python3 -m venv /opt/venv \
    && /opt/venv/bin/pip install --no-cache-dir --upgrade pip west \
    && chown -R vscode:vscode /opt/venv
ENV PATH=/opt/venv/bin:$PATH \
    VIRTUAL_ENV=/opt/venv

# /workspace is backed by a named volume; Docker copies this ownership into it on first use.
RUN mkdir -p /workspace && chown vscode:vscode /workspace \
    && usermod -aG dialout,plugdev vscode
