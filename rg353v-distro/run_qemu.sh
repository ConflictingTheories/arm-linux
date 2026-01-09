#!/bin/bash
# QEMU testing script for RG353V Linux
# Tests the kernel and initramfs without burning to SD card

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

echo "=== RG353V QEMU Test Environment ==="
echo ""
echo "Note: QEMU doesn't have RK3566 machine type, using 'virt' machine"
echo "This tests kernel boot and init execution, but not hardware-specific features"
echo ""
echo "Console output will appear below. Press Ctrl+A then X to exit."
echo ""

# Run QEMU with ARM64 virt machine
# - Uses virtio for simulated hardware
# - Serial console for output
# - virtio-gpu-pci provides DRM device (/dev/dri/card0)
# - 512MB RAM (enough for testing)

qemu-system-aarch64 \
    -machine virt \
    -cpu cortex-a55 \
    -m 512M \
    -kernel "${OUTPUT_DIR}/Image" \
    -initrd "${OUTPUT_DIR}/initramfs.gz" \
    -append "console=ttyAMA0 earlycon=pl011,0x09000000 root=/dev/ram rw panic=1" \
    -nographic \
    -device virtio-gpu-pci \
    -no-reboot

echo ""
echo "=== QEMU session ended ==="
