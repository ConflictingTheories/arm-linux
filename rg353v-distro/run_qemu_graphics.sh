#!/bin/bash
# QEMU testing with graphics (virtio-gpu) for RG353V Linux
# Tests the kernel, initramfs, and graphics output

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
OUTPUT_DIR="${SCRIPT_DIR}/output"

# Check for required files
if [ ! -f "${OUTPUT_DIR}/Image" ]; then
    echo "Error: Kernel not found at ${OUTPUT_DIR}/Image"
    echo "Run './build.sh kernel' first"
    exit 1
fi

if [ ! -f "${OUTPUT_DIR}/initramfs.gz" ]; then
    echo "Error: initramfs not found at ${OUTPUT_DIR}/initramfs.gz"
    echo "Run './build.sh init' first"
    exit 1
fi

echo "=== RG353V QEMU Test Environment (Graphics Mode) ==="
echo ""
echo "A window will open showing the emulated display."
echo "Console output will also appear in this terminal."
echo "Close the QEMU window to exit."
echo ""

# Run QEMU with virtio-gpu for graphics
# - virtio-gpu provides a virtual GPU with framebuffer
# - 640x480 to match RG353V display resolution
# - Serial console still available for debugging

qemu-system-aarch64 \
    -machine virt \
    -cpu cortex-a55 \
    -m 512M \
    -kernel "${OUTPUT_DIR}/Image" \
    -initrd "${OUTPUT_DIR}/initramfs.gz" \
    -append "console=ttyAMA0 earlycon=pl011,0x09000000 root=/dev/ram rw panic=1" \
    -device virtio-gpu-pci \
    -display default,show-cursor=on \
    -serial stdio \
    -no-reboot

echo ""
echo "=== QEMU session ended ==="
