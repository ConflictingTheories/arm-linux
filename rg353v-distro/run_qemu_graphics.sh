#!/bin/bash
# QEMU testing with graphics (virtio-gpu) for RG353V Linux
# Tests the kernel, initramfs, and graphics output

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
OUTPUT_DIR="${SCRIPT_DIR}/output"

# Use debug initramfs if available, otherwise regular
if [ -f "${OUTPUT_DIR}/initramfs_debug.gz" ]; then
    INITRAMFS="${OUTPUT_DIR}/initramfs_debug.gz"
    echo "Using debug initramfs with BusyBox shell"
else
    INITRAMFS="${OUTPUT_DIR}/initramfs.gz"
fi

# Check for required files
if [ ! -f "${OUTPUT_DIR}/Image" ]; then
    echo "Error: Kernel not found at ${OUTPUT_DIR}/Image"
    echo "Run './build.sh kernel' first"
    exit 1
fi

if [ ! -f "${INITRAMFS}" ]; then
    echo "Error: initramfs not found"
    echo "Run './build.sh triangle' or './build.sh debug' first"
    exit 1
fi

echo "=== RG353V QEMU Test Environment (Graphics Mode) ==="
echo ""
echo "A QEMU window will open showing the emulated display."
echo "Console output will also appear in this terminal."
echo ""
echo "Controls:"
echo "  - Close QEMU window to exit"
echo "  - Ctrl+Alt+G to grab/release mouse"
echo "  - Ctrl+Alt+F to toggle fullscreen"
echo ""

# Run QEMU with virtio-gpu for graphics
# - virtio-gpu provides a virtual GPU with DRM support
# - 640x480 to approximate RG353V display resolution
# - Serial console still available for debugging
# - cocoa display for macOS native window

qemu-system-aarch64 \
    -machine virt \
    -cpu cortex-a55 \
    -m 512M \
    -kernel "${OUTPUT_DIR}/Image" \
    -initrd "${INITRAMFS}" \
    -append "console=ttyAMA0 root=/dev/ram rw" \
    -device virtio-gpu-pci \
    -display cocoa \
    -serial stdio \
    -no-reboot

echo ""
echo "=== QEMU session ended ==="
