#!/bin/bash
# Finalize the RG353V SD card image on macOS
# This script formats and populates the boot partition

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
OUTPUT_DIR="${SCRIPT_DIR}/output"
IMAGE_FILE="${OUTPUT_DIR}/rg353v-linux.img"

echo "=== RG353V Image Finalizer for macOS ==="
echo ""

if [ ! -f "${IMAGE_FILE}" ]; then
    echo "Error: Image file not found: ${IMAGE_FILE}"
    echo "Run './build.sh image' first"
    exit 1
fi

# Check for required files
for file in Image rk3566.dtb initramfs.gz; do
    if [ ! -f "${OUTPUT_DIR}/${file}" ]; then
        echo "Error: Required file not found: ${OUTPUT_DIR}/${file}"
        exit 1
    fi
done

echo "Attaching image..."
# Attach the image file
DEVICE=$(hdiutil attach -nomount "${IMAGE_FILE}" | grep -o '/dev/disk[0-9]*' | head -1)

if [ -z "${DEVICE}" ]; then
    echo "Error: Failed to attach image"
    exit 1
fi

echo "Attached as ${DEVICE}"

# Find the boot partition (should be s1 or partition 1)
BOOT_PART="${DEVICE}s1"

echo "Formatting boot partition ${BOOT_PART}..."
# Format as FAT32
newfs_msdos -F 32 -v BOOT "${BOOT_PART}"

echo "Mounting boot partition..."
MOUNT_POINT=$(mktemp -d)
mount -t msdos "${BOOT_PART}" "${MOUNT_POINT}"

echo "Copying boot files..."
cp "${OUTPUT_DIR}/Image" "${MOUNT_POINT}/"
cp "${OUTPUT_DIR}/rk3566.dtb" "${MOUNT_POINT}/"
cp "${OUTPUT_DIR}/initramfs.gz" "${MOUNT_POINT}/"
mkdir -p "${MOUNT_POINT}/extlinux"
cp "${OUTPUT_DIR}/extlinux/extlinux.conf" "${MOUNT_POINT}/extlinux/"

echo "Boot partition contents:"
ls -la "${MOUNT_POINT}/"
ls -la "${MOUNT_POINT}/extlinux/"

echo "Unmounting..."
sync
umount "${MOUNT_POINT}"
rmdir "${MOUNT_POINT}"

echo "Detaching image..."
hdiutil detach "${DEVICE}"

echo ""
echo "=== Image finalized successfully! ==="
echo ""
echo "Final image: ${IMAGE_FILE}"
echo "Size: $(ls -lh "${IMAGE_FILE}" | awk '{print $5}')"
echo ""
echo "To flash to SD card on macOS:"
echo "  1. Insert SD card"
echo "  2. Find device: diskutil list"
echo "  3. Unmount: diskutil unmountDisk /dev/diskN"
echo "  4. Flash: sudo dd if=${IMAGE_FILE} of=/dev/rdiskN bs=4m"
echo ""
echo "Replace /dev/diskN with your SD card device (e.g., /dev/disk4)"
echo "Use /dev/rdiskN (with 'r' prefix) for faster writes"
