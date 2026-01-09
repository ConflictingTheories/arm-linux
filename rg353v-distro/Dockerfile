FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

# Add ARM64 architecture for cross-compilation libraries
RUN dpkg --add-architecture arm64 && \
    apt-get update && \
    apt-get install -y \
        # Cross-compiler toolchain
        gcc-aarch64-linux-gnu \
        g++-aarch64-linux-gnu \
        binutils-aarch64-linux-gnu \
        # Build tools
        make \
        cmake \
        bc \
        bison \
        flex \
        libssl-dev \
        libncurses-dev \
        # Device tree compiler
        device-tree-compiler \
        # Image creation tools
        cpio \
        gzip \
        dosfstools \
        mtools \
        parted \
        fdisk \
        # Git for cloning sources
        git \
        wget \
        curl \
        file \
        # Python for kernel scripts
        python3 \
        python3-pip \
        # U-Boot dependencies
        swig \
        libpython3-dev \
    && rm -rf /var/lib/apt/lists/*

# Install Python packages for U-Boot (pyelftools for ELF parsing)
RUN pip3 install pyelftools

# Set cross-compile environment variables
ENV ARCH=arm64
ENV CROSS_COMPILE=aarch64-linux-gnu-

WORKDIR /work
