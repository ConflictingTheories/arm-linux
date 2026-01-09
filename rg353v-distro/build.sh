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
KERNEL_REPO="https://github.com/rockchip-linux/kernel.git"
KERNEL_BRANCH="develop-5.10"
KERNEL_DIR="${WORK_DIR}/kernel"

# U-Boot configuration
UBOOT_REPO="https://github.com/rockchip-linux/u-boot.git"
UBOOT_BRANCH="next-dev"
UBOOT_DIR="${WORK_DIR}/u-boot"

# RK3566 specific
DEFCONFIG="rockchip_linux_defconfig"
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

# Build GLES triangle (requires libraries on device)
build_triangle() {
    log_info "Building OpenGL ES triangle demo..."
    # Note: This requires Mesa/Mali libraries on target device
    # For now, we use the bare-metal hello_init as the init binary
    docker_run "
        # Copy hello_init as our init binary
        cp build/hello_init build/init
        chmod +x build/init
        
        echo 'Init binary ready:'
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
        
        # Copy init binary
        cp build/init build/rootfs/init
        chmod +x build/rootfs/init
        
        # Create basic device nodes (if not using devtmpfs)
        # These are just placeholders - devtmpfs will populate /dev at runtime
        
        # Create simple init wrapper script
        cat > build/rootfs/sbin/init.sh << 'INITEOF'
#!/bin/sh
# Mount essential filesystems
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev

# Create device directories
mkdir -p /dev/dri
mkdir -p /dev/input

# Set hostname
hostname rg353v

# Run the main init binary
exec /init
INITEOF
        chmod +x build/rootfs/sbin/init.sh
        
        # Pack initramfs
        cd build/rootfs
        find . | cpio -o -H newc 2>/dev/null | gzip > ../initramfs.gz
        
        echo 'initramfs created:'
        ls -lh ../initramfs.gz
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
        
        # Use Rockchip defconfig as base
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- ${DEFCONFIG}
        
        # Enable required features for our use case
        ./scripts/config --enable CONFIG_DRM
        ./scripts/config --enable CONFIG_DRM_ROCKCHIP
        ./scripts/config --enable CONFIG_DRM_PANFROST
        ./scripts/config --enable CONFIG_DRM_GBM
        
        # Input
        ./scripts/config --enable CONFIG_INPUT
        ./scripts/config --enable CONFIG_INPUT_EVDEV
        ./scripts/config --enable CONFIG_KEYBOARD_GPIO
        ./scripts/config --enable CONFIG_INPUT_JOYSTICK
        
        # Backlight
        ./scripts/config --enable CONFIG_BACKLIGHT_CLASS_DEVICE
        ./scripts/config --enable CONFIG_BACKLIGHT_PWM
        
        # GPU
        ./scripts/config --enable CONFIG_MALI_MIDGARD
        ./scripts/config --enable CONFIG_MALI_PLATFORM_NAME=\"rk\"
        
        # Devtmpfs
        ./scripts/config --enable CONFIG_DEVTMPFS
        ./scripts/config --enable CONFIG_DEVTMPFS_MOUNT
        
        # Initramfs support
        ./scripts/config --enable CONFIG_BLK_DEV_INITRD
        ./scripts/config --enable CONFIG_RD_GZIP
        
        # PWM
        ./scripts/config --enable CONFIG_PWM
        ./scripts/config --enable CONFIG_PWM_ROCKCHIP
        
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
    if [ ! -d "${UBOOT_DIR}" ]; then
        log_info "Cloning U-Boot..."
        git clone --depth 1 -b "${UBOOT_BRANCH}" "${UBOOT_REPO}" "${UBOOT_DIR}"
    else
        log_info "U-Boot source already exists at ${UBOOT_DIR}"
    fi
}

# Build U-Boot
build_uboot() {
    log_info "Building U-Boot for RK3566..."
    docker_run "
        cd build/u-boot
        
        # Configure for RK3566 EVB (closest to RG353V)
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- rk3566-evb_defconfig
        
        # Build
        make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j\$(nproc)
    "
    
    # Copy U-Boot artifacts
    if [ -f "${UBOOT_DIR}/u-boot.bin" ]; then
        cp "${UBOOT_DIR}/u-boot.bin" "${OUTPUT_DIR}/"
    fi
    if [ -f "${UBOOT_DIR}/idbloader.img" ]; then
        cp "${UBOOT_DIR}/idbloader.img" "${OUTPUT_DIR}/"
    fi
    if [ -f "${UBOOT_DIR}/u-boot.itb" ]; then
        cp "${UBOOT_DIR}/u-boot.itb" "${OUTPUT_DIR}/"
    fi
    
    log_info "U-Boot saved to ${OUTPUT_DIR}/"
}

# Create bootable SD card image
create_image() {
    log_info "Creating bootable SD card image..."
    
    IMAGE_FILE="${OUTPUT_DIR}/rg353v-linux.img"
    IMAGE_SIZE="256M"
    
    docker_run "
        # Create empty image
        dd if=/dev/zero of=output/rg353v-linux.img bs=1M count=256
        
        # Create partition table
        parted -s output/rg353v-linux.img mklabel gpt
        
        # Create partitions:
        # 1. U-Boot SPL area (raw, no partition) - first 16MB reserved
        # 2. Boot partition (FAT32) - kernel, dtb, initramfs
        # 3. Root partition (ext4) - optional for future use
        
        parted -s output/rg353v-linux.img mkpart boot fat32 16MiB 128MiB
        parted -s output/rg353v-linux.img mkpart rootfs ext4 128MiB 100%
        parted -s output/rg353v-linux.img set 1 boot on
        
        echo 'Partition table created'
    "
    
    log_info "SD card image created at ${IMAGE_FILE}"
    log_info "Image layout:"
    log_info "  0-16MB: U-Boot loader area"
    log_info "  16-128MB: Boot partition (kernel, DTB, initramfs)"
    log_info "  128MB+: Root filesystem"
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
    echo "  image     - Create SD card image"
    echo "  quick     - Quick build (docker + initramfs only, for testing)"
    echo ""
}

# Main
case "${1:-all}" in
    docker)
        setup_dirs
        build_docker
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
