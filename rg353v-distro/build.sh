#!/bin/bash
# RG353V Minimal Linux Distro Build Script
# Builds a minimal ARM64 Linux system for Anbernic RG353V
#
# Usage: ./build.sh [all|docker|kernel|uboot|initramfs|image]

set -e

# Configuration
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="${SCRIPT_DIR}/build"
OUTPUT_DIR="${SCRIPT_DIR}/output"
SRC_DIR="${SCRIPT_DIR}/src"

# Docker image name
DOCKER_IMAGE="rg353v-toolchain"

# Kernel configuration
# Using mainline kernel with Rockchip support (better toolchain compatibility)
KERNEL_REPO="https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git"
KERNEL_BRANCH="linux-6.6.y"
KERNEL_DIR="${WORK_DIR}/kernel"

# U-Boot configuration (mainline with Anbernic support)
UBOOT_REPO="https://github.com/u-boot/u-boot.git"
UBOOT_BRANCH="v2024.10"
UBOOT_DIR="${WORK_DIR}/u-boot"

# RK3566 specific
DEFCONFIG="defconfig"
DTB_NAME="rk3566-anbernic-rg353v.dtb"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

log_info() {
    echo -e "${GREEN}[INFO]${NC} $1"
}

log_warn() {
    echo -e "${YELLOW}[WARN]${NC} $1"
}

log_error() {
    echo -e "${RED}[ERROR]${NC} $1"
}

# Create required directories
setup_dirs() {
    log_info "Setting up directories..."
    mkdir -p "${WORK_DIR}"
    mkdir -p "${OUTPUT_DIR}"
    mkdir -p "${WORK_DIR}/rootfs"
}

# Build Docker toolchain image
build_docker() {
    log_info "Building Docker cross-compiler toolchain..."
    docker build -t "${DOCKER_IMAGE}" "${SCRIPT_DIR}"
}

# Run command in Docker container
docker_run() {
    docker run --rm \
        -v "${SCRIPT_DIR}:/work" \
        -w /work \
        "${DOCKER_IMAGE}" \
        bash -c "$1"
}

# Build the minimal hello init (no libc)
build_hello_init() {
    log_info "Building minimal hello init..."
    docker_run "
        aarch64-linux-gnu-gcc \
            -nostdlib \
            -static \
            -fno-pie -no-pie \
            -O2 \
            src/hello_init.c \
            -o build/hello_init
        
        echo 'Verifying binary...'
        file build/hello_init
    "
}

# Build framebuffer triangle game engine
build_triangle() {
    log_info "Building framebuffer triangle game engine..."
    docker_run "
        # Build the triangle demo with framebuffer support
        aarch64-linux-gnu-gcc \
            -static \
            -O2 \
            -o build/triangle_fb \
            src/triangle_fb.c \
            -lm
        
        echo 'Triangle FB demo built:'
        file build/triangle_fb
        ls -lh build/triangle_fb
        
        # Build the DRM-capable triangle demo (for QEMU virtio-gpu)
        aarch64-linux-gnu-gcc \
            -static \
            -O2 \
            -o build/triangle_drm \
            src/triangle_drm.c \
            -lm
        
        echo 'Triangle DRM demo built:'
        file build/triangle_drm
        ls -lh build/triangle_drm
        
        # Use DRM version as default init (works in both QEMU and real hardware)
        cp build/triangle_drm build/init
        chmod +x build/init
        
        # Also copy both versions for manual testing
        cp build/triangle_fb build/game_fb
        cp build/triangle_drm build/game_drm
        
        echo 'Init binary ready:'
        file build/init
    "
}

# Build BusyBox for debug shell
build_busybox() {
    log_info "Building BusyBox for debug shell..."
    docker_run "
        cd build
        
        # Download BusyBox if not present
        if [ ! -d busybox ]; then
            wget -q https://busybox.net/downloads/busybox-1.36.1.tar.bz2
            tar xjf busybox-1.36.1.tar.bz2
            mv busybox-1.36.1 busybox
            rm busybox-1.36.1.tar.bz2
        fi
        
        cd busybox
        
        # Configure BusyBox with static build and minimal features
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- defconfig
        
        # Enable static linking
        sed -i 's/# CONFIG_STATIC is not set/CONFIG_STATIC=y/' .config
        
        # Build
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j\$(nproc)
        
        # Install to a staging directory
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- CONFIG_PREFIX=../busybox_install install
        
        echo 'BusyBox built:'
        ls -lh busybox
        file busybox
    "
}

# Create debug initramfs with BusyBox
build_debug_initramfs() {
    log_info "Creating debug initramfs with BusyBox..."
    
    docker_run "
        rm -rf build/rootfs_debug
        mkdir -p build/rootfs_debug/{bin,sbin,usr/bin,usr/sbin,dev,proc,sys,etc,lib,tmp,var,run,root}
        mkdir -p build/rootfs_debug/dev/dri
        mkdir -p build/rootfs_debug/dev/input
        
        # Copy BusyBox and symlinks
        cp -a build/busybox_install/* build/rootfs_debug/
        
        # Copy game engine binaries
        cp build/triangle_drm build/rootfs_debug/game
        cp build/triangle_fb build/rootfs_debug/game_fb
        chmod +x build/rootfs_debug/game build/rootfs_debug/game_fb
        
        # Copy debug init script
        cp src/debug_init.sh build/rootfs_debug/init
        chmod +x build/rootfs_debug/init
        
        # Create device nodes
        mknod -m 666 build/rootfs_debug/dev/null c 1 3 2>/dev/null || true
        mknod -m 666 build/rootfs_debug/dev/zero c 1 5 2>/dev/null || true
        mknod -m 666 build/rootfs_debug/dev/console c 5 1 2>/dev/null || true
        mknod -m 666 build/rootfs_debug/dev/tty c 5 0 2>/dev/null || true
        mknod -m 666 build/rootfs_debug/dev/fb0 c 29 0 2>/dev/null || true
        
        # Create /etc/passwd and /etc/group
        echo 'root:x:0:0:root:/root:/bin/sh' > build/rootfs_debug/etc/passwd
        echo 'root:x:0:' > build/rootfs_debug/etc/group
        
        # Pack debug initramfs
        cd build/rootfs_debug
        find . | cpio -o -H newc 2>/dev/null | gzip > ../initramfs_debug.gz
        
        echo 'Debug initramfs created:'
        ls -lh ../initramfs_debug.gz
        echo 'BusyBox applets:'
        ls bin/ | wc -l
        echo 'Contents (first 30 files):'
        find . -type f | head -30
    "
    
    cp "${WORK_DIR}/initramfs_debug.gz" "${OUTPUT_DIR}/"
    log_info "Debug initramfs saved to ${OUTPUT_DIR}/initramfs_debug.gz"
}

# Build simple init (hello world only)
build_simple_init() {
    log_info "Building simple init (hello world)..."
    docker_run "
        cp build/hello_init build/init
        chmod +x build/init
        echo 'Simple init ready:'
        file build/init
    "
}

# Create initramfs
build_initramfs() {
    log_info "Creating initramfs..."
    
    # Create rootfs structure
    docker_run "
        rm -rf build/rootfs
        mkdir -p build/rootfs/{bin,sbin,dev,proc,sys,etc,lib,tmp,var,run}
        mkdir -p build/rootfs/dev/dri
        mkdir -p build/rootfs/dev/input
        
        # Copy init binary
        cp build/init build/rootfs/init
        chmod +x build/rootfs/init
        
        # Create console and null devices (basic ones kernel expects)
        # Note: devtmpfs will create the real devices at runtime
        mknod -m 666 build/rootfs/dev/null c 1 3 2>/dev/null || true
        mknod -m 666 build/rootfs/dev/zero c 1 5 2>/dev/null || true
        mknod -m 666 build/rootfs/dev/console c 5 1 2>/dev/null || true
        mknod -m 666 build/rootfs/dev/tty c 5 0 2>/dev/null || true
        mknod -m 666 build/rootfs/dev/fb0 c 29 0 2>/dev/null || true
        
        # Create a minimal /etc/inittab (not used since we run init directly)
        echo 'console::respawn:/init' > build/rootfs/etc/inittab
        
        # Pack initramfs (using newc format for kernel)
        cd build/rootfs
        find . | cpio -o -H newc 2>/dev/null | gzip > ../initramfs.gz
        
        echo 'initramfs created:'
        ls -lh ../initramfs.gz
        echo 'Contents:'
        find . -type f | head -20
    "
    
    cp "${WORK_DIR}/initramfs.gz" "${OUTPUT_DIR}/"
    log_info "initramfs saved to ${OUTPUT_DIR}/initramfs.gz"
}

# Clone kernel source
clone_kernel() {
    if [ ! -d "${KERNEL_DIR}" ]; then
        log_info "Cloning Rockchip kernel..."
        git clone --depth 1 -b "${KERNEL_BRANCH}" "${KERNEL_REPO}" "${KERNEL_DIR}"
    else
        log_info "Kernel source already exists at ${KERNEL_DIR}"
    fi
}

# Configure kernel
configure_kernel() {
    log_info "Configuring kernel for RK3566..."
    docker_run "
        cd build/kernel
        
        # Use default ARM64 defconfig as base
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- ${DEFCONFIG}
        
        # Enable Rockchip platform
        ./scripts/config --enable CONFIG_ARCH_ROCKCHIP
        
        # Enable required features for our use case
        ./scripts/config --enable CONFIG_DRM
        ./scripts/config --enable CONFIG_DRM_ROCKCHIP
        ./scripts/config --enable CONFIG_ROCKCHIP_VOP2
        ./scripts/config --enable CONFIG_DRM_PANFROST
        
        # QEMU virtio-gpu support (for local testing)
        ./scripts/config --enable CONFIG_DRM_VIRTIO_GPU
        ./scripts/config --enable CONFIG_VIRTIO
        ./scripts/config --enable CONFIG_VIRTIO_PCI
        ./scripts/config --enable CONFIG_VIRTIO_MMIO
        ./scripts/config --enable CONFIG_DRM_FBDEV_EMULATION
        ./scripts/config --set-val CONFIG_DRM_FBDEV_OVERALLOC 100
        
        # Display panel
        ./scripts/config --enable CONFIG_DRM_PANEL
        ./scripts/config --enable CONFIG_DRM_PANEL_SIMPLE
        ./scripts/config --enable CONFIG_DRM_PANEL_EDP
        ./scripts/config --module CONFIG_DRM_PANEL_NEWVISION_NV3051D
        
        # Input
        ./scripts/config --enable CONFIG_INPUT
        ./scripts/config --enable CONFIG_INPUT_EVDEV
        ./scripts/config --enable CONFIG_KEYBOARD_GPIO
        ./scripts/config --enable CONFIG_INPUT_JOYSTICK
        ./scripts/config --enable CONFIG_JOYSTICK_ADC
        
        # Backlight
        ./scripts/config --enable CONFIG_BACKLIGHT_CLASS_DEVICE
        ./scripts/config --enable CONFIG_BACKLIGHT_PWM
        
        # Devtmpfs
        ./scripts/config --enable CONFIG_DEVTMPFS
        ./scripts/config --enable CONFIG_DEVTMPFS_MOUNT
        
        # Initramfs support
        ./scripts/config --enable CONFIG_BLK_DEV_INITRD
        ./scripts/config --enable CONFIG_RD_GZIP
        
        # PWM
        ./scripts/config --enable CONFIG_PWM
        ./scripts/config --enable CONFIG_PWM_ROCKCHIP
        
        # ADC for analog sticks
        ./scripts/config --enable CONFIG_IIO
        ./scripts/config --enable CONFIG_ROCKCHIP_SARADC
        
        # Storage
        ./scripts/config --enable CONFIG_MMC
        ./scripts/config --enable CONFIG_MMC_SDHCI
        ./scripts/config --enable CONFIG_MMC_SDHCI_PLTFM
        ./scripts/config --enable CONFIG_MMC_DW
        ./scripts/config --enable CONFIG_MMC_DW_ROCKCHIP
        
        # Serial console
        ./scripts/config --enable CONFIG_SERIAL_8250
        ./scripts/config --enable CONFIG_SERIAL_8250_CONSOLE
        ./scripts/config --enable CONFIG_SERIAL_8250_DW
        
        # Clocks
        ./scripts/config --enable CONFIG_COMMON_CLK_ROCKCHIP
        
        # Regulators
        ./scripts/config --enable CONFIG_REGULATOR
        ./scripts/config --enable CONFIG_REGULATOR_FIXED_VOLTAGE
        ./scripts/config --enable CONFIG_REGULATOR_RK808
        
        # Update config
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
    "
}

# Build kernel
build_kernel() {
    log_info "Building kernel..."
    docker_run "
        cd build/kernel
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- Image dtbs -j\$(nproc)
    "
    
    # Copy artifacts
    cp "${KERNEL_DIR}/arch/arm64/boot/Image" "${OUTPUT_DIR}/"
    
    # Look for RG353V DTB
    DTB_PATH=$(find "${KERNEL_DIR}/arch/arm64/boot/dts" -name "*rg353*.dtb" -o -name "*rk3566*.dtb" 2>/dev/null | head -1)
    if [ -n "${DTB_PATH}" ]; then
        cp "${DTB_PATH}" "${OUTPUT_DIR}/rk3566.dtb"
        log_info "Copied DTB from ${DTB_PATH}"
    else
        log_warn "No RG353V DTB found, will need custom DTB"
    fi
    
    log_info "Kernel and DTB saved to ${OUTPUT_DIR}/"
}

# Clone U-Boot source
clone_uboot() {
    # U-Boot will be cloned inside Docker due to symlink issues on macOS
    log_info "U-Boot will be cloned inside Docker container during build"
}

# Build U-Boot
build_uboot() {
    log_info "Building U-Boot for RK3566 (inside Docker)..."
    
    # U-Boot needs symlinks that don't work on macOS volumes, so we build entirely in Docker
    docker run --rm \
        -v "$(pwd)/output:/output" \
        "${DOCKER_IMAGE}" /bin/bash -c "
        set -e
        
        cd /tmp
        
        # Clone Rockchip rkbin for proprietary blobs (DDR init, ATF)
        echo 'Fetching Rockchip proprietary blobs...'
        git clone --depth 1 https://github.com/rockchip-linux/rkbin.git
        
        # Find the appropriate blobs for RK3566
        ROCKCHIP_TPL=\$(find rkbin -name 'rk3566_ddr_*.bin' | sort -r | head -1)
        BL31=\$(find rkbin -name 'rk3568_bl31_*.elf' | sort -r | head -1)
        
        echo \"Using TPL: \$ROCKCHIP_TPL\"
        echo \"Using BL31: \$BL31\"
        
        # Clone U-Boot to /tmp (inside container filesystem, not mounted volume)
        git clone --depth 1 -b master https://source.denx.de/u-boot/u-boot.git
        cd u-boot
        
        # Configure for Anbernic RG353/RG503 series
        make CROSS_COMPILE=aarch64-linux-gnu- anbernic-rgxx3-rk3566_defconfig
        
        # Build with proprietary blobs
        make CROSS_COMPILE=aarch64-linux-gnu- \\
             ROCKCHIP_TPL=../\$ROCKCHIP_TPL \\
             BL31=../\$BL31 \\
             -j\$(nproc)
        
        # Copy artifacts to output
        cp -v u-boot-rockchip.bin /output/ 2>/dev/null || true
        cp -v u-boot.bin /output/ 2>/dev/null || true
        cp -v idbloader.img /output/ 2>/dev/null || true
        cp -v u-boot.itb /output/ 2>/dev/null || true
        
        echo 'U-Boot build complete!'
    "
    
    log_info "U-Boot saved to ${OUTPUT_DIR}/"
}

# Create bootable SD card image
create_image() {
    log_info "Creating bootable SD card image..."
    
    IMAGE_FILE="${OUTPUT_DIR}/rg353v-linux.img"
    
    # Create image with U-Boot written (doesn't need privileged)
    docker_run "
        cd output
        
        # Create 256MB image
        dd if=/dev/zero of=rg353v-linux.img bs=1M count=256
        
        # Write U-Boot to image (Rockchip layout)
        # idbloader.img goes at sector 64 (32KB offset)
        dd if=idbloader.img of=rg353v-linux.img seek=64 conv=notrunc
        
        # u-boot.itb goes at sector 16384 (8MB offset)  
        dd if=u-boot.itb of=rg353v-linux.img seek=16384 conv=notrunc
        
        # Create partition table (starting after U-Boot area)
        parted -s rg353v-linux.img mklabel gpt
        
        # Boot partition starts at 16MB (after U-Boot)
        parted -s rg353v-linux.img mkpart boot fat32 16MiB 128MiB
        parted -s rg353v-linux.img mkpart rootfs ext4 128MiB 100%
        parted -s rg353v-linux.img set 1 boot on
        
        echo 'Base image with U-Boot created!'
    "
    
    # Create extlinux config
    mkdir -p "${OUTPUT_DIR}/extlinux"
    cat > "${OUTPUT_DIR}/extlinux/extlinux.conf" << 'EXTLINUX'
TIMEOUT 30
DEFAULT rg353v

LABEL rg353v
    MENU LABEL RG353V Minimal Linux
    LINUX /Image
    FDT /rk3566.dtb
    INITRD /initramfs.gz
    APPEND console=ttyS2,1500000 earlycon=uart8250,mmio32,0xfe660000 root=/dev/ram rw
EXTLINUX
    
    log_info ""
    log_info "=========================================="
    log_info "SD card image created at ${IMAGE_FILE}"
    log_info "=========================================="
    log_info ""
    log_info "To complete setup, run these commands on Linux:"
    log_info ""
    log_info "  # Attach loop device"
    log_info "  sudo losetup -P /dev/loop0 ${IMAGE_FILE}"
    log_info ""
    log_info "  # Format boot partition"
    log_info "  sudo mkfs.vfat -F 32 -n BOOT /dev/loop0p1"
    log_info ""
    log_info "  # Mount and copy files"
    log_info "  sudo mount /dev/loop0p1 /mnt"
    log_info "  sudo cp ${OUTPUT_DIR}/Image /mnt/"
    log_info "  sudo cp ${OUTPUT_DIR}/rk3566.dtb /mnt/"
    log_info "  sudo cp ${OUTPUT_DIR}/initramfs.gz /mnt/"
    log_info "  sudo mkdir -p /mnt/extlinux"
    log_info "  sudo cp ${OUTPUT_DIR}/extlinux/extlinux.conf /mnt/extlinux/"
    log_info "  sudo umount /mnt"
    log_info "  sudo losetup -d /dev/loop0"
    log_info ""
    log_info "  # Flash to SD card"
    log_info "  sudo dd if=${IMAGE_FILE} of=/dev/sdX bs=4M status=progress"
    log_info ""
    log_info "OR: Flash directly to SD card and copy boot files:"
    log_info ""
    log_info "  sudo dd if=${IMAGE_FILE} of=/dev/sdX bs=4M status=progress"
    log_info "  # Then mount /dev/sdX1 and copy boot files"
    log_info ""
}

# Create boot configuration
create_boot_config() {
    log_info "Creating boot configuration..."
    
    # Create extlinux config for U-Boot
    mkdir -p "${OUTPUT_DIR}/extlinux"
    cat > "${OUTPUT_DIR}/extlinux/extlinux.conf" << 'EOF'
LABEL rg353v-linux
    LINUX /Image
    FDT /rk3566.dtb
    INITRD /initramfs.gz
    APPEND console=ttyS2,1500000 root=/dev/ram rw rootwait earlycon=uart8250,mmio32,0xfe660000
EOF
    
    log_info "Boot config created at ${OUTPUT_DIR}/extlinux/extlinux.conf"
}

# Print usage
usage() {
    echo "RG353V Linux Distro Build System"
    echo ""
    echo "Usage: $0 [command]"
    echo ""
    echo "Commands:"
    echo "  all       - Build everything (docker, kernel, uboot, initramfs, image)"
    echo "  docker    - Build Docker cross-compiler image only"
    echo "  kernel    - Build Linux kernel only"
    echo "  uboot     - Build U-Boot bootloader only"
    echo "  initramfs - Build initramfs only"
    echo "  triangle  - Build triangle game engine and initramfs"
    echo "  debug     - Build debug image with BusyBox shell"
    echo "  image     - Create SD card image"
    echo "  quick     - Quick build (docker + initramfs only, for testing)"
    echo "  qemu      - Run in QEMU emulator"
    echo "  qemu-debug - Run debug build in QEMU with shell"
    echo ""
}

# Main
case "${1:-all}" in
    docker)
        setup_dirs
        build_docker
        ;;
    triangle)
        setup_dirs
        build_hello_init
        build_triangle
        build_initramfs
        log_info "Triangle demo built! Run './run_qemu.sh' to test"
        ;;
    debug)
        setup_dirs
        build_docker
        build_hello_init
        build_triangle
        build_busybox
        build_debug_initramfs
        log_info ""
        log_info "=========================================="
        log_info "Debug build complete!"
        log_info "=========================================="
        log_info "Debug initramfs: ${OUTPUT_DIR}/initramfs_debug.gz"
        log_info ""
        log_info "To test: ./build.sh qemu-debug"
        log_info ""
        ;;
    qemu)
        exec "${SCRIPT_DIR}/run_qemu.sh"
        ;;
    qemu-debug)
        # Run QEMU with debug initramfs
        INITRAMFS="${OUTPUT_DIR}/initramfs_debug.gz"
        if [ ! -f "${INITRAMFS}" ]; then
            log_error "Debug initramfs not found. Run './build.sh debug' first."
            exit 1
        fi
        log_info "Starting QEMU with debug build..."
        qemu-system-aarch64 \
            -M virt \
            -cpu cortex-a55 \
            -m 512M \
            -kernel "${OUTPUT_DIR}/Image" \
            -initrd "${INITRAMFS}" \
            -append "console=ttyAMA0 rw" \
            -nographic \
            -device virtio-gpu-pci
        ;;
    kernel)
        setup_dirs
        clone_kernel
        configure_kernel
        build_kernel
        ;;
    uboot)
        setup_dirs
        clone_uboot
        build_uboot
        ;;
    initramfs)
        setup_dirs
        build_hello_init
        build_triangle
        build_initramfs
        ;;
    image)
        create_image
        create_boot_config
        ;;
    quick)
        setup_dirs
        build_docker
        build_hello_init
        build_triangle
        build_initramfs
        log_info "Quick build complete! Output in ${OUTPUT_DIR}/"
        ;;
    all)
        setup_dirs
        build_docker
        clone_kernel
        configure_kernel
        build_kernel
        clone_uboot
        build_uboot
        build_hello_init
        build_triangle
        build_initramfs
        create_image
        create_boot_config
        log_info "Full build complete! Output in ${OUTPUT_DIR}/"
        ;;
    *)
        usage
        exit 1
        ;;
esac
