# RG353V Minimal Linux Distro

A minimal, custom Linux distribution for the Anbernic RG353V handheld game console.
This is designed to boot directly into a custom game engine using OpenGL ES 2.0.

## ✅ Build Status

**Successfully built and ready to flash!**

| Component | Status | Size |
|-----------|--------|------|
| Docker Toolchain | ✅ Built | Ubuntu 22.04 + aarch64-linux-gnu |
| Linux Kernel | ✅ Built | 41MB (mainline 6.6.y) |
| U-Boot | ✅ Built | 2MB ITB + 196KB idbloader |
| Init | ✅ Built | 1.3KB (bare-metal hello world) |
| SD Card Image | ✅ Ready | 256MB |

### Quick Flash (macOS)

```bash
diskutil list                                    # Find your SD card
diskutil unmountDisk /dev/diskN                  # Unmount it
sudo dd if=output/rg353v-linux.img of=/dev/rdiskN bs=4m  # Flash
```

## Overview

This project builds a bare-metal Linux system that:
- Boots directly into your custom game engine (no desktop, no shell)
- Uses DRM/KMS for direct framebuffer rendering
- Supports GPIO buttons and analog sticks as input
- Includes PWM backlight control
- Implements soft-reset recovery (PID 1 restart loop)

## Architecture

```
┌─────────────────────────────────────────────────────────┐
│                    Hardware (RG353V)                     │
│  RK3566 SoC, Mali-G52 GPU, 640x480 LCD, GPIO buttons    │
└─────────────────────────────────────────────────────────┘
                           │
┌─────────────────────────────────────────────────────────┐
│                      U-Boot                              │
│  Loads kernel, DTB, and initramfs from SD/eMMC          │
└─────────────────────────────────────────────────────────┘
                           │
┌─────────────────────────────────────────────────────────┐
│                    Linux Kernel                          │
│  RK3566 BSP, DRM, GPIO-keys, PWM backlight, Panfrost    │
└─────────────────────────────────────────────────────────┘
                           │
┌─────────────────────────────────────────────────────────┐
│                     initramfs                            │
│  Minimal rootfs with your game engine as /init (PID 1)  │
└─────────────────────────────────────────────────────────┘
                           │
┌─────────────────────────────────────────────────────────┐
│                   Your Game Engine                       │
│  EGL + GLES2 via GBM/KMS, libevdev for input            │
└─────────────────────────────────────────────────────────┘
```

## Prerequisites

- macOS (Apple Silicon / M4 supported)
- Docker Desktop for Mac
- At least 10GB free disk space
- An SD card (8GB+) for testing

## Quick Start

### 1. Build the Docker Toolchain

```bash
cd rg353v-distro
./build.sh docker
```

### 2. Build Everything

```bash
./build.sh all
```

This will:
1. Build the Docker cross-compiler image
2. Clone and build the Rockchip kernel
3. Clone and build U-Boot
4. Build the minimal init binary
5. Create the initramfs
6. Generate a bootable SD card image

### 3. Quick Test Build (No Kernel)

For faster iteration, build just the initramfs:

```bash
./build.sh quick
```

## Directory Structure

```
rg353v-distro/
├── Dockerfile              # Cross-compiler toolchain
├── build.sh                # Main build script
├── README.md               # This file
├── src/
│   ├── hello_init.c        # Minimal PID 1 test binary
│   └── triangle_gles.c     # OpenGL ES triangle demo
├── dts/
│   └── rk3566-anbernic-rg353v.dts  # Device tree source
├── config/
│   └── rg353v_kernel.config        # Kernel config fragment
├── build/                  # Build artifacts (generated)
│   ├── kernel/            # Kernel source
│   ├── u-boot/            # U-Boot source
│   ├── rootfs/            # initramfs contents
│   └── initramfs.gz       # Packed initramfs
└── output/                 # Final outputs (generated)
    ├── Image              # Linux kernel
    ├── rk3566.dtb         # Device tree blob
    ├── initramfs.gz       # Root filesystem
    ├── u-boot.bin         # Bootloader
    └── rg353v-linux.img   # Bootable SD image
```

## Build Commands

| Command | Description |
|---------|-------------|
| `./build.sh docker` | Build Docker cross-compiler image |
| `./build.sh kernel` | Build Linux kernel |
| `./build.sh uboot` | Build U-Boot bootloader |
| `./build.sh initramfs` | Build initramfs with init binary |
| `./build.sh image` | Create bootable SD card image |
| `./build.sh quick` | Quick build (docker + initramfs only) |
| `./build.sh all` | Build everything |

## Flashing to SD Card

After building, flash the image to an SD card:

```bash
# Find your SD card device (careful - wrong device = data loss!)
diskutil list

# Unmount SD card
diskutil unmountDisk /dev/diskN

# Flash image (replace N with your disk number)
sudo dd if=output/rg353v-linux.img of=/dev/rdiskN bs=4m status=progress

# Eject
diskutil eject /dev/diskN
```

## Device Tree

The device tree (`dts/rk3566-anbernic-rg353v.dts`) defines:

- **Backlight**: PWM-controlled via pwm4
- **GPIO Keys**: All face buttons, D-pad, shoulders, triggers
- **Analog Sticks**: ADC-based joystick input
- **Display**: DSI panel (NV3051D compatible)
- **Storage**: eMMC and SD card

### Button Mapping

| Physical | Linux Code | Description |
|----------|------------|-------------|
| D-Pad Up | BTN_DPAD_UP | D-pad up |
| D-Pad Down | BTN_DPAD_DOWN | D-pad down |
| D-Pad Left | BTN_DPAD_LEFT | D-pad left |
| D-Pad Right | BTN_DPAD_RIGHT | D-pad right |
| A | BTN_EAST | Face button A |
| B | BTN_SOUTH | Face button B |
| X | BTN_NORTH | Face button X |
| Y | BTN_WEST | Face button Y |
| L1 | BTN_TL | Left shoulder |
| R1 | BTN_TR | Right shoulder |
| L2 | BTN_TL2 | Left trigger |
| R2 | BTN_TR2 | Right trigger |
| Start | BTN_START | Start button |
| Select | BTN_SELECT | Select button |

## Kernel Configuration

Key kernel options (`config/rg353v_kernel.config`):

- DRM/KMS with Rockchip VOP2
- Panfrost GPU driver (open source Mali)
- GPIO keys for buttons
- PWM backlight
- SAR ADC for analog sticks
- Devtmpfs for auto device node creation

## Developing Your Game Engine

### Graphics

Your engine should:
1. Open `/dev/dri/card0`
2. Create GBM device and surface
3. Initialize EGL with GBM platform
4. Render with GLES2

See `src/triangle_gles.c` for a complete example.

### Input

Read buttons from `/dev/input/eventX` using:
- Raw `read()` syscalls
- libevdev
- Or poll/epoll for async input

### Backlight Control

```c
// Adjust brightness (0-255)
int fd = open("/sys/class/backlight/backlight/brightness", O_WRONLY);
write(fd, "128", 3);
close(fd);
```

### Soft Reset

Wrap your main loop to restart on crash:

```c
void _start(void) {
    while (1) {
        run_game();  // Returns on crash/exit
        // Automatically restarts
    }
}
```

## Troubleshooting

### Black Screen on Boot
- Check DTB matches hardware revision
- Verify DRM/KMS drivers are built-in (not modules)
- Check bootargs: `console=ttyS2,1500000`

### No Input Events
- Verify `/dev/input/eventX` exists
- Check GPIO key driver is enabled
- Run `evtest` to debug (add to rootfs)

### GPU/Graphics Errors
- Ensure `/dev/dri/card0` exists
- Check Panfrost or Mali driver loaded
- Verify EGL/GLES libraries match driver

### Kernel Panic
- Check U-Boot bootargs
- Verify initramfs is compressed correctly
- Ensure init binary is statically linked

## Resources

- [Rockchip Linux Wiki](http://opensource.rock-chips.com/)
- [Linux Kernel Device Tree Documentation](https://www.kernel.org/doc/Documentation/devicetree/)
- [Buildroot Documentation](https://buildroot.org/docs.html)
- [Mesa Panfrost Driver](https://docs.mesa3d.org/drivers/panfrost.html)

## License

MIT License - See LICENSE file for details.
