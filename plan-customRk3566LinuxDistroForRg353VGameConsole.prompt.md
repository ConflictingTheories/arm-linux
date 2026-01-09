# Custom RK3566 Linux Distro for RG353V Game Console

Build a minimal Linux distro on RK3566 (RG353V) that boots directly into a custom game console engine using OpenGL ES, with soft reset recovery.

**Goal:** Purpose-built appliance (not emulator stack) leveraging upstream Linux and vendor BSP for reliability.

---

## Architecture

### High-Level Stack

```
┌─────────────────────────────────────────────────────────┐
│                    USERSPACE                            │
│  ┌─────────────────────────────────────────────────┐   │
│  │  Game Engine (PID 1)                            │   │
│  │  - Static ELF binary (aarch64)                  │   │
│  │  - EGL + GLES2 via GBM/KMS                      │   │
│  │  - Input via /dev/input/eventX                  │   │
│  │  - Backlight via /sys/class/backlight           │   │
│  └─────────────────────────────────────────────────┘   │
│                          │                              │
│  ┌─────────────────────────────────────────────────┐   │
│  │  Graphics Libraries                             │   │
│  │  - libEGL, libGLESv2, libgbm                    │   │
│  │  - Mesa (Panfrost) OR Mali proprietary blobs   │   │
│  └─────────────────────────────────────────────────┘   │
├─────────────────────────────────────────────────────────┤
│                     KERNEL                              │
│  ┌─────────────────────────────────────────────────┐   │
│  │  Linux Kernel (BSP 4.19/5.x or Mainline 6.x)   │   │
│  │  - DRM/KMS (display)                            │   │
│  │  - GPIO keys (input)                            │   │
│  │  - PWM backlight                                │   │
│  │  - Panfrost/Mali GPU driver                     │   │
│  └─────────────────────────────────────────────────┘   │
│                          │                              │
│  ┌─────────────────────────────────────────────────┐   │
│  │  Device Tree Blob (.dtb)                        │   │
│  │  - rk3566-anbernic-rg353v.dtb                   │   │
│  │  - Hardware description (GPIO, PWM, display)   │   │
│  └─────────────────────────────────────────────────┘   │
├─────────────────────────────────────────────────────────┤
│                   BOOTLOADER                            │
│  ┌─────────────────────────────────────────────────┐   │
│  │  U-Boot (Rockchip fork)                         │   │
│  │  - Loads kernel + DTB + initramfs               │   │
│  │  - Boot script configuration                    │   │
│  └─────────────────────────────────────────────────┘   │
│                          │                              │
│  ┌─────────────────────────────────────────────────┐   │
│  │  SPL / Miniloader                               │   │
│  │  - DRAM initialization                          │   │
│  │  - Loads U-Boot                                 │   │
│  └─────────────────────────────────────────────────┘   │
├─────────────────────────────────────────────────────────┤
│                   HARDWARE                              │
│  RK3566 SoC (Quad Cortex-A55, Mali-G52 GPU)            │
│  Anbernic RG353V                                        │
└─────────────────────────────────────────────────────────┘
```

### Boot Sequence

1. **ROM Loader** → finds/loads miniloader from SPI/eMMC/SD
2. **SPL** → initializes RAM
3. **SPL** → loads U-Boot
4. **U-Boot** → loads kernel (Image), DTB, initramfs
5. **Kernel** → parses DTB, initializes drivers, starts PID 1
6. **Init (Game Engine)** → runs as PID 1, owns the display

### Key References

| Resource | URL | Purpose |
|----------|-----|---------|
| Rockchip Wiki | http://opensource.rock-chips.com/wiki_Main_Page | Boot chain, image assembly |
| Rockchip Kernel | https://github.com/rockchip-linux/kernel | BSP kernel source |
| Rockchip U-Boot | https://github.com/rockchip-linux/u-boot | Bootloader source |
| Upstream Linux | https://kernel.org | Mainline kernel |
| Buildroot | https://buildroot.org | Rootfs build system |
| Mesa/Panfrost | https://docs.mesa3d.org/drivers/panfrost.html | Open-source GPU driver |
| JELOS/ROCKNIX | https://github.com/JustEnoughLinuxOS | Community OS reference |
| Armbian RK3566 | https://www.armbian.com | Board support reference |

### GPU Driver Decision

| Option | Pros | Cons |
|--------|------|------|
| **Panfrost (mainline)** | Open source, future-proof, clean | Slower, requires mainline kernel |
| **Mali blobs (BSP)** | Fast, vendor-supported | Proprietary, tied to BSP kernel |

**Recommendation:** Start with BSP + Mali for PoC, migrate to Panfrost for production.

---

## Notes

### 1. Toolchain & Build Environment

#### Cross-Compilation Toolchain
- **Toolchain:** `aarch64-linux-gnu-gcc` (GCC 11/12+)
- **Packages:** `gcc-aarch64-linux-gnu`, `binutils-aarch64-linux-gnu`
- **Verify:** `file <binary>` → `ELF 64-bit LSB executable, ARM aarch64`

#### Docker Environment (macOS M4)
```dockerfile
FROM ubuntu:22.04

RUN dpkg --add-architecture arm64 && \
    apt-get update && \
    apt-get install -y \
      gcc-aarch64-linux-gnu \
      binutils-aarch64-linux-gnu \
      libegl-dev:arm64 \
      libgles2-mesa-dev:arm64 \
      libgbm-dev:arm64 \
      cpio gzip \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /work
```

#### Build Artifacts
| Artifact | Description |
|----------|-------------|
| `Image` | Kernel binary (`arch/arm64/boot/Image`) |
| `*.dtb` | Device tree blob (`arch/arm64/boot/dts/rockchip/`) |
| `initramfs.gz` | Compressed root filesystem with init |
| `init` | Static ARM64 game engine binary |

---

### 2. Kernel Configuration

#### Essential Config Options
```
# Graphics
CONFIG_DRM=y
CONFIG_DRM_ROCKCHIP=y
CONFIG_DRM_MIPI_DSI=y
CONFIG_DRM_PANEL=y
CONFIG_DRM_PANEL_NEWVISION_NV3051D=y  # RG353V panel

# GPU (choose one)
CONFIG_DRM_PANFROST=y                  # Open source
# OR Mali blobs via out-of-tree module

# Input
CONFIG_INPUT=y
CONFIG_INPUT_KEYBOARD=y
CONFIG_KEYBOARD_GPIO=y
CONFIG_INPUT_EVDEV=y

# Backlight
CONFIG_BACKLIGHT_CLASS_DEVICE=y
CONFIG_BACKLIGHT_PWM=y

# GPIO
CONFIG_GPIO_ROCKCHIP=y
CONFIG_GPIOLIB=y

# Filesystem
CONFIG_DEVTMPFS=y
CONFIG_DEVTMPFS_MOUNT=y
```

#### Build Commands
```bash
# Clone BSP kernel
git clone https://github.com/rockchip-linux/kernel -b rockchip-6.1
cd kernel

# Configure
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- rockchip_linux_defconfig

# Customize (enable drivers built-in, not modules)
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- menuconfig

# Build
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- Image dtbs -j$(nproc)
```

#### Kernel Source Locations
| Subsystem | Source Path |
|-----------|-------------|
| GPIO keys | `drivers/input/keyboard/gpio-keys.c` |
| PWM backlight | `drivers/backlight/pwm_bl.c` |
| Display panel | `drivers/gpu/drm/panel/` |
| Panfrost GPU | `drivers/gpu/drm/panfrost/` |
| Device trees | `arch/arm64/boot/dts/rockchip/` |

---

### 3. Device Tree

#### Syntax Fundamentals

| Concept | Syntax | Example |
|---------|--------|---------|
| Node | `name@address { }` | `gpio@ff720000 { }` |
| Property (string) | `prop = "value";` | `compatible = "pwm-backlight";` |
| Property (integer) | `prop = <value>;` | `reg = <0x1000>;` |
| Property (array) | `prop = <a b c>;` | `pwms = <&pwm4 0 25000 0>;` |
| Phandle reference | `&label` | `power-supply = <&vcc_sys>;` |
| Label | `label: node { }` | `pwm4: pwm@fe004000 { }` |
| Boolean | `property;` | `status;` (presence = true) |
| Status | `status = "okay";` | Enable/disable node |

#### RG353V Device Tree Snippets

**Backlight (PWM-controlled):**
```dts
backlight: backlight {
    compatible = "pwm-backlight";
    power-supply = <&vcc_sys>;
    pwms = <&pwm4 0 25000 0>;  /* phandle, channel, period_ns, flags */
};

&pwm4 {
    status = "okay";
};
```

**GPIO Keys (buttons):**
```dts
gpio_keys {
    compatible = "gpio-keys";
    
    button-a {
        gpios = <&gpio3 RK_PC2 GPIO_ACTIVE_LOW>;
        label = "EAST";
        linux,code = <BTN_EAST>;
    };
    
    button-b {
        gpios = <&gpio3 RK_PC3 GPIO_ACTIVE_LOW>;
        label = "SOUTH";
        linux,code = <BTN_SOUTH>;
    };
    
    button-dpad-left {
        gpios = <&gpio3 RK_PA6 GPIO_ACTIVE_LOW>;
        label = "DPAD-LEFT";
        linux,code = <BTN_DPAD_LEFT>;
    };
    
    button-dpad-right {
        gpios = <&gpio3 RK_PA5 GPIO_ACTIVE_LOW>;
        label = "DPAD-RIGHT";
        linux,code = <BTN_DPAD_RIGHT>;
    };
};
```

#### DTB Workflow
```bash
# Decompile stock DTB to inspect
dtc -I dtb -O dts rk3566-anbernic-rg353v.dtb > board.dts

# Edit board.dts as needed

# Recompile
dtc -I dts -O dtb -o my-rg353v.dtb board.dts
```

---

### 4. Bootloader (U-Boot)

#### U-Boot Build
```bash
git clone https://github.com/rockchip-linux/u-boot
cd u-boot

CROSS_COMPILE=aarch64-linux-gnu- make rk3566_defconfig
CROSS_COMPILE=aarch64-linux-gnu- make -j$(nproc)
```

#### Boot Script
```
setenv bootargs console=ttyS2,1500000 root=/dev/ram
load mmc 0:1 ${kernel_addr_r} Image
load mmc 0:1 ${fdt_addr_r} rk3566-anbernic-rg353v.dtb
load mmc 0:1 ${ramdisk_addr_r} initramfs.gz
booti ${kernel_addr_r} ${ramdisk_addr_r} ${fdt_addr_r}
```

#### Image Layout
Rockchip boot images use specific partition layouts. Reference community images (JELOS/ROCKNIX) for exact offsets:
- Miniloader/SPL at offset 0x40
- U-Boot at offset 0x4000
- Kernel partition
- Rootfs partition

---

### 5. Graphics (OpenGL ES)

#### Runtime Requirements
- `/dev/dri/card0` (DRM/KMS device)
- EGL implementation (Mesa or Mali)
- GLES2/3 implementation
- Display mode set (KMS)

#### No Desktop Required
- No X11, Wayland, SDL, GLFW needed
- Use EGL + GBM + KMS directly
- Console-style fullscreen rendering

#### Minimal GLES Triangle (EGL+GBM)
```c
#include <fcntl.h>
#include <gbm.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

void _start(void) {
    int drm = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    struct gbm_device *gbm = gbm_create_device(drm);
    
    EGLDisplay dpy = eglGetDisplay(gbm);
    eglInitialize(dpy, NULL, NULL);
    
    // ... EGL config, context, surface setup ...
    
    for (;;) {
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        eglSwapBuffers(dpy, esurf);
    }
}
```

#### Graphics Libraries
| Library | Package (arm64) | Purpose |
|---------|-----------------|---------|
| libEGL | `libegl-dev:arm64` | EGL interface |
| libGLESv2 | `libgles2-mesa-dev:arm64` | OpenGL ES 2.0 |
| libgbm | `libgbm-dev:arm64` | Generic buffer management |

---

### 6. Input Subsystem

#### Input Device Nodes
- Buttons: `/dev/input/eventX`
- Analog sticks: `/dev/input/eventY` (via ADC)

#### Reading Input
```bash
# List input devices
ls /dev/input/

# Test button events
evtest /dev/input/event0
```

#### Userspace Options
| Method | Notes |
|--------|-------|
| `libevdev` | Clean C library for evdev |
| Raw `read()` | Direct syscall on event device |
| `libinput` | Higher-level, more dependencies |

---

### 7. Backlight Control

#### Sysfs Interface
```bash
# Read current brightness
cat /sys/class/backlight/backlight/brightness

# Set brightness (0-255 typically)
echo 128 > /sys/class/backlight/backlight/brightness

# Read max brightness
cat /sys/class/backlight/backlight/max_brightness
```

#### Kernel Requirements
- `CONFIG_BACKLIGHT_PWM=y`
- `CONFIG_BACKLIGHT_CLASS_DEVICE=y`
- Device tree backlight node properly configured

---

### 8. Init & Soft Reset

#### PID 1 as Game Engine
Your game engine runs as PID 1. If it exits, kernel panics.

**Basic init script wrapper:**
```sh
#!/bin/sh
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev

export LD_LIBRARY_PATH=/usr/lib

# Restart loop for soft reset
while true; do
    /usr/bin/game_engine --fullscreen
    sleep 1
done
```

**Bare-metal PID 1 (no shell):**
```c
void _start(void) {
    // Game loop
    for (;;) {
        run_game();
        sync();
    }
    // Never exits - crash = instant restart
}
```

#### Recovery Behavior
- Game crash → loop restarts instantly
- Kernel stays alive
- No systemd, no desktop, pure appliance

---

### 9. Rootfs (Buildroot)

#### Buildroot Setup
```bash
git clone https://github.com/buildroot/buildroot
cd buildroot

make menuconfig
# Target: AArch64
# Toolchain: external or internal
# Init system: busybox or custom
# Graphics: Mesa + GBM
# Custom packages: your game engine

make
# Outputs: output/images/rootfs.tar, rootfs.ext4
```

#### Minimal Initramfs
```bash
mkdir -p rootfs/{bin,sbin,proc,sys,dev}
cp game_engine rootfs/bin/init
chmod +x rootfs/bin/init

cd rootfs
find . | cpio -o -H newc | gzip > ../initramfs.gz
```

---

## Troubleshooting

### Issue Tracking Log

| Issue | Symptom | Cause | Resolution | Status |
|-------|---------|-------|------------|--------|
| Black screen | No display output | DTB mismatch | Decompile stock DTB, verify panel/backlight nodes | |
| Kernel panic | Boot hangs after kernel load | PID 1 missing/crashes | Verify init binary is static, correct arch, infinite loop | |
| No `/dev/dri/card0` | Graphics init fails | DRM not enabled | Enable `CONFIG_DRM=y`, `CONFIG_DRM_ROCKCHIP=y` | |
| No input events | `/dev/input/` empty | GPIO keys driver missing | Enable `CONFIG_KEYBOARD_GPIO=y`, check DTB | |
| Backlight not working | Screen dark | PWM not configured | Check `&pwm4` status, backlight node in DTB | |
| Wrong resolution | Display distorted | DTB panel timing | Match DTB to hardware revision (screen variant) | |
| Static link fails | Build errors | Missing arm64 libs | Install `:arm64` packages in Docker | |

### Diagnostic Commands

```bash
# Check kernel boot args
cat /proc/cmdline

# Check DRM devices
ls -la /dev/dri/

# Check input devices
cat /proc/bus/input/devices

# Check backlight
ls /sys/class/backlight/

# Check loaded modules (if using modules)
lsmod

# Check kernel config
zcat /proc/config.gz | grep DRM

# Check device tree
ls /proc/device-tree/
```

### Common Pitfalls

1. **DTB Hardware Revision Mismatch**
   - RG353V has multiple screen revisions
   - Use DTB matching your exact hardware
   - Decompile and compare stock DTBs

2. **Drivers as Modules vs Built-in**
   - Initramfs boots before modules load
   - Build essential drivers as `=y` not `=m`
   - Verify with `grep CONFIG_* .config`

3. **Serial Console for Debugging**
   - Default: `console=ttyS2,1500000`
   - Connect UART for boot logs
   - Essential for debugging black screens

4. **SD Card First, eMMC Later**
   - Always test on SD before flashing eMMC
   - Easier recovery from bad images
   - Use `dd` or Balena Etcher

5. **Static Linking**
   - `-static` flag for initramfs binaries
   - Avoids libc/library mismatches
   - Larger binary but self-contained

---

## Implementation Steps

### Phase 1: Minimal Boot (Proof of Life)
- [ ] Set up Docker cross-compile environment
- [ ] Build static "Hello RG353V" binary
- [ ] Create initramfs with binary as init
- [ ] Test in QEMU ARM64

### Phase 2: Kernel + DTB
- [ ] Clone Rockchip BSP kernel
- [ ] Configure with required drivers (built-in)
- [ ] Build kernel + RG353V DTB
- [ ] Boot with initramfs on QEMU

### Phase 3: Graphics
- [ ] Add GLES headers to Docker
- [ ] Build minimal triangle program
- [ ] Verify DRM/KMS setup
- [ ] Test on real hardware

### Phase 4: Input + Backlight
- [ ] Verify DTB has GPIO keys
- [ ] Enable backlight control
- [ ] Read input events in userspace
- [ ] Integrate with game engine

### Phase 5: Full System
- [ ] Set up Buildroot
- [ ] Build complete rootfs
- [ ] Add game engine
- [ ] Implement soft reset loop
- [ ] Flash to SD card
- [ ] Test on RG353V

---

## Reference Conversation

Skip to content
Chat history



You said:
Down to business. Lets talk shop. I need to build an RK3566 linux distro with a custom game console software which launches at boot, recovers (soft reset), and can load up, play games.

The problem is that is hard to find official documentation, driver information, and guides that apply for the RG353V console by anbernic which is what i am building my poc on. 

I am not looking to run emulators, it is my own game console engine I am trying to load. It will be cross compiled and run on opengl ES
ChatGPT said:
Totally on the same wavelength: you want a lean, purpose-built Linux distro on an RK3566 device (RG353V) that boots straight into your own game engine, with reliable reboot/soft-reset behavior, and not an emulator stack. There are pieces of the ecosystem out there — but it’s fragmented and often tied to retro front-ends — so let’s unpack it in a way that’s actually actionable for you.

The Landscape First
The RG353V is an RK3566 device — Mali-G52 GPU, 64-bit ARM — and historically most custom OS images for it have used Rockchip’s BSP (Board Support Package) 4.19 Linux with Mali drivers and basic KMS/DRM graphics output. That’s important because it means you’re working with older kernel and GPU support unless you move to a mainline stack yourself. 

There are community projects like JELOS, ArkOS, ROCKNIX, etc., that have images for these devices. They’ll give you plenty of reference material — boot setup, device trees, scripts, packaging — even if you don’t use them wholesale. 

However, official vendor docs are scarce for the RG353V itself, and a lot of devs simply reverse-engineer the boot process and DTBs (device tree blobs) from existing images. That’s where understanding how the Rockchip boot chain and device tree works becomes critical.

What You Need to Build a Custom Linux
For your distro you effectively need three pieces:

1. Universal Cross-Compile Toolchain
Rockchip/embedded folks use an aarch64 cross-compile toolchain — typically GCC 11/12+. Package names will look like:

aarch64-linux-gnu-gcc
aarch64-linux-gnu-ld
aarch64-linux-gnu-objcopy
These allow you to compile your kernel, modules, and userland all on your x86 build host.

2. Bootloader: U-Boot + Rockchip Miniloader
Rockchip devices use a two-stage boot:

miniloader/SPL — handles DRAM init

U-Boot proper — loads kernel + dtb + initramfs

You’ll start here. Get the U-Boot sources (Rockchip fork), enable the RK3566 board defconfig, then cross-build:

git clone U-Boot ROCKCHIP U-Boot
CROSS_COMPILE=aarch64-linux-gnu- make rk3566_*.defconfig
CROSS_COMPILE=aarch64-linux-gnu-make -j$(nproc)
Config is key: choose the build that matches your hardware (screen timing, eMMC/SD slot). Pack U-Boot, SPL, and your binary into flash layout. Vendors often put this in flash.bin or a partition layout described in their images. (The open-source Rockchip Wiki shows how to assemble images.) 

3. Kernel + Device Tree + Drivers
This is where the majority of pain hides.

Device Trees describe all hardware to the kernel. RG353V variants often have multiple dtb variants to handle different screens and revisions — e.g., an rk3566-OC.dtb versus rk3566-OC.dtb.v2. Community OSes often fix TVs and screens just by swapping these. 

If you want to roll your own kernel (mainline or patched), you’ll need:

the Rockchip BSP kernel source for RK3566 (usually 4.x or 5.x depending on image)

Mali GPU drivers (or Panfrost if you prefer mainline Open-Source GPU)

corresponding device trees

Compilation skeleton looks like:

make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- rockchip_linux_defconfig
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j$(nproc)
You’ll generate Image/zImage, modules, and dtbs.

Device trees: your image’s boot/ folder will have a bunch of rk3566-*.dtb. Decompile them with dtc to inspect and tweak pinmux/timings. Use that as your baseline. 

Building the Root Filesystem
For the OS itself, you have a few good paths:

Buildroot — this is the cleanest way to get a minimal embedded Linux with only what you care about (your engine + system services). It handles cross-toolchain + kernel + rootfs in one place. It lets you define:

init system (you’ll want a minimal one for fast boot)

graphics libs (EGL/GLES, maybe direct KMS)

your engine binary

custom init-script to launch your engine

With Buildroot, your rootfs is just a tarball you have loaded as rootfs.img.

make menuconfig
# customize
make
# outputs: rootfs.img
init in Buildroot can be a simple shell script that sets mode and execs your engine.

Booting Straight to Your Game Engine
To have your system always start your game:

Your init (PID 1) should exec your engine. For example, on a minimal Buildroot rootfs:

#!/bin/sh
# kernel framebuffer /dev/dri/card0, or EGL setup
mount -t proc proc /proc
mount -t sysfs sysfs /sys

# Optional: set GPU modes / loads
export LD_LIBRARY_PATH=/usr/lib

exec /usr/bin/my_game_engine --fullscreen
This is more robust than launching from a desktop or shell wrapper — your engine gets PID 1 and restarts cleanly if it exits.

For soft reset behavior, it’s neat to trap signals or write a little watchdog loop around your engine:

while true; do
  /usr/bin/my_game_engine
  sleep 1
done
It’s crude, but it gives near instantaneous recover from crash.

Quick Boot Process Recap (Concrete)
Rockchip devices boot roughly like this:

ROM loader finds and loads the miniloader from SPI/eMMC/SD

SPL initializes RAM

SPL loads U-Boot

U-Boot loads:

kernel (Image / Image.gz)

dtb

optional initramfs or rootfs partition

Kernel unpacks, starts init

Your init launches your engine

Both U-Boot and kernel are cross-compiled and packed into an SD image that either boots directly (from SD) or flashes into eMMC. You can base your image layout on community rocks like ROCKNIX or JELOS, stripping what you don’t need. 

Practical Tips From the Trenches
Device tree quirks: users repeatedly ran into mismatched DTBs and screens, requiring manual replacement from the vendor stock images. That tells you your build must exactly match the HW revision of your console. 

Use an SD first: Don’t flash eMMC until your build boots reliably from SD. Tools like dd, Balena Etcher, or native Linux dd are your friends.

Graphics: if you go mainline kernel + Panfrost, you get opensource drivers — but older Mali drivers are proprietary and require the BSP stack. That trade affects whether you can use GLES with EGL and the versions available.

Summary Without Jargon
Get the toolchain, compile bootloader + kernel + dtb, generate a rootfs (Buildroot) that runs your engine as init, and test from SD. Piece by piece you own the stack.

There’s no big official walk-through for RG353V itself, but the Rockchip sources + device trees + examples from community distributions give you enough to bootstrap your own distribution.

If you want, I can provide a step-by-step: minimal rootfs + cross-compile + SD image workflow tailored to RK3566 with commands you can literally paste into a Linux box. Let me know.

You said:
Where does one learn all this in depth. Clearly people have figured it out. Where can I learn likewise
ChatGPT said:
This is the right question. Not “what repo do I clone,” but “where did the people who can do this actually learn it.”

Short answer: there is no single place. Everyone who can build a console-grade Linux stack learned it by orbiting three gravity wells at once: upstream Linux, silicon vendors, and embedded weirdos. The trick is knowing how to orbit without getting lost.

Let’s de-romanticize it and then map the path.

First: the uncomfortable truth
Nobody learned this from RG353V documentation.
Nobody learned this from Anbernic.
Nobody learned this from a neat tutorial.

They learned it by reading source code, device trees, boot logs, and mailing list arguments, then slowly internalizing a mental model of how Linux boots on real hardware.

This is a craft tradition, not a course.

Once you accept that, it gets easier.

The Three Pillars You Actually Need to Study
1. Upstream Linux (not distros)
If you don’t understand upstream Linux, embedded work feels like black magic forever.

You should be fluent in:

Kernel boot flow (start_kernel → init → userspace)

Device Tree philosophy (hardware described, not discovered)

DRM/KMS vs framebuffer

init systems at the conceptual level (PID 1 is a contract)

Where people actually learn this:

Linux kernel documentation (boring, correct, essential)

Kernel source itself (arch/arm64/boot/, drivers/gpu/, drivers/input/)

LKML discussions (yes, even the grumpy ones)

This teaches you what Linux expects, regardless of hardware.

Once this clicks, vendor BSPs stop feeling alien and start feeling merely annoying.

2. Vendor BSP Reality (Rockchip World)
This is where ideal Linux meets silicon pragmatism.

Rockchip (like all SoC vendors) ships:

Forked kernels

Out-of-tree drivers

Binary blobs (GPU, video)

Board-specific U-Boot hacks

People learn this by:

Reading Rockchip’s BSP trees

Diffing vendor kernels against mainline

Studying existing board support (DTBs especially)

This is where you learn:

Why mainline purity loses to “it boots”

How DRAM init, clocks, pinmux, and regulators actually work

Why GPU drivers dictate kernel choice

Nobody likes this layer. Everyone needs it.

3. Embedded Builders (the quiet masters)
This is the most important and least obvious pillar.

The people who know how to do this hang out in:

Buildroot land

Yocto land

Armbian land

Random GitHub repos with terrifying commit histories

They don’t write tutorials. They leave breadcrumbs.

You learn by:

Reading Buildroot configs

Studying init scripts

Watching how others launch straight into apps

Seeing how crashes are handled without systemd

This teaches you:

How minimal Linux actually works

How to own the boot experience

How to treat Linux as a component, not an OS

Console builders live here.

The Actual Learning Path (Compressed)
Here’s the honest progression most people go through, whether they admit it or not:

Break Linux on purpose

Boot logs become readable instead of scary

Kernel panic messages start making sense

Decompile DTBs

Suddenly hardware stops being mystical

You realize the “board” is just a text file

Build a kernel that boots but does nothing

No graphics, no input, no storage

This is a rite of passage

Bring up one subsystem at a time

Display first

Input second

GPU last (always last)

Replace the desktop with a single binary

This is the “console moment”

Linux becomes invisible

At that point, you’re no longer “learning embedded Linux.”
You’re doing it.

Why Documentation Feels Missing (and isn’t)
You’re looking for:

“Here is how to build a custom Linux console on RK3566”

That document cannot exist because:

Every board is different

Every screen is different

Every power tree is different

Every GPU stack is political

Instead, knowledge lives as:

Code

Commits

Mailing list fights

Comments that look trivial but aren’t

This is why people seem gatekeepy. They aren’t. They just learned by osmosis over time.

The Mental Shift That Unlocks Everything
Stop thinking:

“I need documentation for the RG353V”

Start thinking:

“I need to understand Linux-on-ARM well enough that the RG353V becomes obvious”

Once that happens:

DTBs stop being intimidating

Bootloaders stop being mysterious

“Launch at boot” becomes trivial

Soft reset becomes a policy decision, not a hack

That’s the line between user and builder.

Why You’re Actually Well-Positioned
Given your background:

You already understand systems

You already understand engines

You already distrust surface-level answers

You already think in architectures

This isn’t a leap for you. It’s a translation problem.

You’re learning a dialect spoken by:

Kernel devs

Hardware vendors

Embedded hermits

Once you speak it, you’ll realize most “console OSes” are surprisingly simple.

Where This Naturally Leads
People who go down this path almost always end up:

Writing their own init

Owning the boot animation

Treating Linux as firmware

Ignoring desktops entirely

Shipping appliances, not computers

That’s exactly where a custom game console belongs.

If you want, next we can:

Map a 12-week self-directed learning arc

Do a guided “read this code, then this file” walkthrough

Or dissect a real RK3566 boot chain line by line

Not as tutorials — as apprenticeship.

You said:
So this is useless. I want you to actually teach me these things. No discuss the theory of learning them....
ChatGPT said:
Good. Then we stop circling the mountain and start climbing it.

I’m going to teach, not philosophize. No meta. No vibes. Concrete skill acquisition. We will proceed the way embedded people actually learn: build a minimal system, observe it, modify it, repeat. Each step gives you a mental primitive you will reuse forever.

We start below RK3566 so nothing feels magical later.

LESSON 0 — What You Are Actually Building
A Linux console is four binaries and one text file:

Boot ROM (fixed, in silicon)

U-Boot (you control)

Linux kernel (you control)

Root filesystem (you control)

Device Tree (.dtb) ← this is the key

Everything else is decoration.

We will build the smallest possible version of this and then add graphics and input.

LESSON 1 — Cross-Compilation (non-negotiable)
You must be able to answer:

“What architecture is this binary built for?”

Install toolchain (example on Linux host):

sudo apt install gcc-aarch64-linux-gnu
Verify:

aarch64-linux-gnu-gcc -v
Compile a hello world:

// hello.c
#include <stdio.h>
int main() {
    puts("Hello ARM");
    while(1);
}
Build:

aarch64-linux-gnu-gcc hello.c -static -o hello_arm64
Check:

file hello_arm64
You should see:

ELF 64-bit LSB executable, ARM aarch64

If this feels trivial: good. It must.

LESSON 2 — What “Booting Linux” Actually Means
Linux boot is not magic.

U-Boot does exactly three things:

Loads kernel into RAM

Loads DTB into RAM

Jumps to kernel entry point

Kernel then:

Parses DTB

Initializes drivers

Starts PID 1

That’s it.

If PID 1 exits → kernel panics.

LESSON 3 — PID 1 (This Is Your Console)
Create a fake rootfs:

mkdir rootfs
cd rootfs
mkdir bin sbin proc sys dev
Copy your binary:

cp hello_arm64 bin/init
chmod +x bin/init
Yes. Your init is your game.

Pack it:

find . | cpio -o -H newc | gzip > initramfs.gz
Now you have:

Kernel

initramfs

No shell

No desktop

No systemd

Pure console appliance

This is how real consoles work.

LESSON 4 — Device Trees (Stop Fearing Them)
DTB = hardware description. Nothing more.

Decompile one from your RG353V:

dtc -I dtb -O dts rk3566-anbernic.dtb > board.dts
Read it.

You are looking for:

chosen { bootargs = "..."; }

memory { reg = <...>; }

display, panel, backlight

gpio-keys (buttons)

This file tells Linux what exists.
Linux does not probe hardware.

If display doesn’t work → DTB is wrong.
If buttons don’t work → DTB is wrong.

99% of embedded issues are DTB issues.

LESSON 5 — Kernel Without Fear
Clone kernel (Rockchip BSP or mainline):

git clone https://github.com/rockchip-linux/kernel
cd kernel
Configure:

make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- defconfig
Build:

make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- Image -j$(nproc)
Artifacts:

arch/arm64/boot/Image

arch/arm64/boot/dts/rockchip/*.dtb

You do not need to understand all config options.
You need to know:

CONFIG_DRM

CONFIG_INPUT

CONFIG_FB

CONFIG_DEVTMPFS

LESSON 6 — U-Boot (Minimal Understanding)
U-Boot script:

setenv bootargs console=ttyS2,1500000 root=/dev/ram
load mmc 0:1 ${kernel_addr_r} Image
load mmc 0:1 ${fdt_addr_r} rk3566.dtb
load mmc 0:1 ${ramdisk_addr_r} initramfs.gz
booti ${kernel_addr_r} ${ramdisk_addr_r} ${fdt_addr_r}
This is the whole spell.

No incantations.
No ceremony.

LESSON 7 — Graphics (Your Engine’s Home)
On RK3566 you have two real options:

Vendor Mali blobs

Fast

Ugly

BSP kernel

Panfrost (mainline)

Clean

Slower

Future-proof

You want:

/dev/dri/card0

EGL

GLES2/3

Test presence:

ls /dev/dri
If absent → DRM not configured.

Your engine will use:

EGL + GBM (no X11)

Direct KMS fullscreen

This is how consoles draw.

LESSON 8 — Soft Reset (Correct Way)
Your game is PID 1.

So:

for (;;) {
    run_game();
    sync();
}
Crash → instant restart.
Exit → instant restart.
Kernel stays alive.

That’s real console behavior.

What You Should Do Right Now
Build hello_arm64

Create initramfs

Boot kernel + initramfs in QEMU (yes, first)

Replace hello with a minimal GLES test

Then move to RK3566 hardware

We are not done — this is foundation.
But now you are learning by doing, not reading folklore.

How I Can Continue Teaching You
We can proceed in actual lessons, not essays:

Next: QEMU ARM64 boot in 15 minutes

Next: Reading RK3566 boot logs line by line

Next: DRM/KMS minimal fullscreen renderer

Next: Input subsystem + GPIO buttons

Next: Packaging SD image layout for Anbernic

Each step produces something tangible.

Say the word lesson 9 and we continue.

You said:
Great. Now I am working on a Mac M4 arm laptop. I have docker as well. 

I need you to setup the absolute most bare bones build script. It must be just that very simple hello world program that can run on the anbernic rg353v - as bare bones as you described
ChatGPT said:
Excellent. Now we do this for real, on macOS (Apple Silicon), with Docker, and no fluff.

Goal:
Produce one ARM64 static binary, packaged as /init, bootable on RG353V via initramfs.
No graphics. No kernel build yet. Just proof of life.

You will end this with a file that would run as PID 1 on the Anbernic.

OVERVIEW (what we are building)
From macOS → Docker → ARM64 Linux:

hello.c
  ↓
aarch64-linux-gnu-gcc (inside container)
  ↓
init  (static ARM64 ELF)
  ↓
initramfs.gz
This is exactly the minimal console foundation.

STEP 1 — Project layout (on macOS)
Create a clean directory:

mkdir rg353v-min
cd rg353v-min
Create hello.c:

#include <unistd.h>

void _start(void) {
    const char msg[] = "HELLO RG353V\n";
    write(1, msg, sizeof(msg)-1);
    for (;;) { }
}
Notes:

No libc

No main

_start is the real entry point

Infinite loop so PID 1 never exits

This is bare-metal userspace Linux.

STEP 2 — Dockerfile (cross-compiler)
Create Dockerfile:

FROM ubuntu:22.04

RUN apt-get update && \
    apt-get install -y \
        gcc-aarch64-linux-gnu \
        binutils-aarch64-linux-gnu \
        cpio \
        gzip \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /work
Build it:

docker build -t rg353v-toolchain .
STEP 3 — Build script (absolute minimum)
Create build.sh:

#!/bin/bash
set -e

docker run --rm -v "$PWD:/work" rg353v-toolchain bash -c "
aarch64-linux-gnu-gcc \
  -nostdlib \
  -static \
  -fno-pie -no-pie \
  hello.c \
  -o init

mkdir -p rootfs
cp init rootfs/init

cd rootfs
find . | cpio -o -H newc | gzip > ../initramfs.gz
"
Make it executable:

chmod +x build.sh
Run it:

./build.sh
STEP 4 — Verify the artifact (critical)
Check the binary:

file init
You must see:

ELF 64-bit LSB executable, ARM aarch64, statically linked
Check the initramfs:

ls -lh initramfs.gz
Congrats. This file is bootable Linux userspace.

WHAT YOU JUST BUILT (important)
This initramfs:

Has no shell

Has no libc

Has no dependencies

Can run as PID 1

Would print to serial / framebuffer console

Would survive forever

On RG353V, once kernel boots, this will show:

HELLO RG353V
and freeze — intentionally.

That is success.

WHY THIS WORKS ON RG353V
Because:

RK3566 is ARM64

Linux ABI is stable

Static binary avoids libc mismatch

_start bypasses runtime entirely

PID 1 only needs write()

This will run on:

RG353V

Raspberry Pi

Rock64

QEMU ARM64

Literally any ARM64 Linux

NEXT STEP (logical continuation)
Next lesson options — pick one:

Boot this in QEMU ARM64 (no hardware yet)

Add /proc + /sys mounts

Add framebuffer write

Turn this into a restartable loop

Swap hello → minimal GLES stub

Attach this to an RG353V kernel + DTB

Say which one.

You said:
Great - I need a basic opengl ES triangle on boot
ChatGPT said:
Good. Now we add real graphics, but we do it in the least magical way possible.

I’m going to be very explicit about what is assumed and what is not, because OpenGL ES is where people usually get lied to by tutorials.

What this step actually means (no bullshit)
To draw a GLES triangle at boot you need four things at runtime on the device:

/dev/dri/card0 (DRM/KMS)

EGL implementation

OpenGL ES implementation

A display mode already set (or set by you)

You do not need:

X11

Wayland

SDL

GLFW

systemd

We will use:

EGL + GBM + KMS

Mesa userspace (Panfrost or Mali blobs later)

Right now, we focus on userspace correctness. Kernel/DTB comes next.

PART A — Minimal GLES Triangle Program
This is the smallest sane EGL + GLES2 triangle that works on DRM.

Create triangle.c:

#define _GNU_SOURCE
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

#include <gbm.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

static const char *vs_src =
    "attribute vec2 pos;"
    "void main(){"
    "  gl_Position = vec4(pos, 0.0, 1.0);"
    "}";

static const char *fs_src =
    "precision mediump float;"
    "void main(){"
    "  gl_FragColor = vec4(1.0, 0.2, 0.2, 1.0);"
    "}";

GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

void _start(void) {
    int drm = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);

    struct gbm_device *gbm = gbm_create_device(drm);

    EGLDisplay dpy = eglGetDisplay(gbm);
    eglInitialize(dpy, NULL, NULL);

    static const EGLint cfg_attribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_NONE
    };

    EGLConfig cfg;
    EGLint n;
    eglChooseConfig(dpy, cfg_attribs, &cfg, 1, &n);

    static const EGLint ctx_attribs[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE
    };

    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attribs);

    struct gbm_surface *surf =
        gbm_surface_create(gbm, 640, 480,
                           GBM_FORMAT_XRGB8888,
                           GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);

    EGLSurface esurf = eglCreateWindowSurface(dpy, cfg, surf, NULL);

    eglMakeCurrent(dpy, esurf, esurf, ctx);

    GLuint vs = compile(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile(GL_FRAGMENT_SHADER, fs_src);

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glUseProgram(prog);

    GLfloat verts[] = {
         0.0f,  0.6f,
        -0.6f, -0.6f,
         0.6f, -0.6f
    };

    GLint loc = glGetAttribLocation(prog, "pos");
    glVertexAttribPointer(loc, 2, GL_FLOAT, GL_FALSE, 0, verts);
    glEnableVertexAttribArray(loc);

    for (;;) {
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        eglSwapBuffers(dpy, esurf);
    }
}
This is real console rendering.

No training wheels.

PART B — Docker Toolchain with GLES Headers
Now we need ARM64 Mesa headers for cross-compile.

Update Dockerfile:

FROM ubuntu:22.04

RUN dpkg --add-architecture arm64 && \
    apt-get update && \
    apt-get install -y \
      gcc-aarch64-linux-gnu \
      binutils-aarch64-linux-gnu \
      libegl-dev:arm64 \
      libgles2-mesa-dev:arm64 \
      libgbm-dev:arm64 \
      cpio gzip \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /work
Rebuild:

docker build -t rg353v-gles .
PART C — Build Script (bare metal userspace)
Update build.sh:

#!/bin/bash
set -e

docker run --rm -v "$PWD:/work" rg353v-gles bash -c "
aarch64-linux-gnu-gcc \
  -nostdlib \
  -static \
  -fno-pie -no-pie \
  triangle.c \
  -lEGL -lGLESv2 -lgbm \
  -o init

mkdir -p rootfs
cp init rootfs/init

cd rootfs
find . | cpio -o -H newc | gzip > ../initramfs.gz
"
Run:

./build.sh
Verify:

file init
You should still see ARM aarch64, static.

What will happen on real RG353V (important)
Kernel boots

DRM initializes display

/dev/dri/card0 appears

Your program runs as PID 1

Red triangle appears

System never exits

If any of these are missing:

Black screen

Freeze

Silent failure

That’s expected. Graphics is unforgiving.

Why this is the correct foundation
This is:

Console-correct

Emulator-free

Desktop-free

Engine-ready

From here:

Replace triangle with your renderer

Add input via /dev/input/event*

Add soft reset loop

Add asset loading

Add audio (ALSA)

This is exactly how commercial embedded consoles are structured.

Next concrete steps (pick one)
Kernel config for DRM/KMS on RK3566

Device Tree: enabling display + backlight

Panfrost vs Mali userspace decision

Input (buttons → engine events)

Replacing initramfs with real rootfs

Booting this on RG353V SD card

Say which one and we continue building — not talking.

You said:
Enable device input, backlight, and configure for RG353V
ChatGPT said:
This gets practical, concrete, and actionable — exactly what you need to properly enable input, backlight, and correct RG353V device tree configuration for your custom Linux distro.

You already have a minimal initramfs and GLES triangle; now you integrate real hardware support by adding the correct device tree bindings and kernel config so the display backlight and buttons actually work.

WHY DEVICE TREE IS THE HEART OF INPUT & BACKLIGHT
On ARM SoCs like RK3566, drivers don’t magically probe hardware. Every GPIO, every button, every PWM backlight must be described in the device tree. The kernel then uses that description to:

register the power‑controlled backlight interface

register buttons as input events (/dev/input/event*)

configure pinmux & clocks correctly

tie all of it to the kernel input and backlight subsystems

This isn’t optional — without it there is no hardware support.

REAL RG353V DEVICE TREE SNIPPET
Here’s the relevant part of the official upstream device tree for RG353V (as found in Linux sources). This is exactly what you want to integrate into your custom kernel build:

/ {
    ...

    backlight: backlight {
        compatible = "pwm-backlight";
        power-supply = <&vcc_sys>;
        pwms = <&pwm4 0 25000 0>;
    };

    &gpio_keys_control {
        button-a {
            gpios = <&gpio3 RK_PC2 GPIO_ACTIVE_LOW>;
            label = "EAST";
            linux,code = <BTN_EAST>;
        };
        button-left {
            gpios = <&gpio3 RK_PA6 GPIO_ACTIVE_LOW>;
            label = "DPAD-LEFT";
            linux,code = <BTN_DPAD_LEFT>;
        };
        button-right {
            gpios = <&gpio3 RK_PA5 GPIO_ACTIVE_LOW>;
            label = "DPAD-RIGHT";
            linux,code = <BTN_DPAD_RIGHT>;
        };
        button-y {
            gpios = <&gpio3 RK_PC1 GPIO_ACTIVE_LOW>;
            label = "WEST";
            linux,code = <BTN_WEST>;
        };
        /* additional buttons follow same pattern */
    };

    &pwm4 {
        status = "okay";
    };

    /* display panel / backlight connections follow in the &dsi0 section */
};
This snippet comes straight from the upstream Linux device tree for rk3566-anbernic-rg353v.dts:

defines a PWM‑controlled backlight

maps physical buttons to Linux input codes

sets pinmux and necessary GPIOs for those buttons and display backlight. 

WHAT EACH PART DOES (PRACTICALLY)
Backlight block

backlight: backlight {
    compatible = "pwm-backlight";
    power-supply = <&vcc_sys>;
    pwms = <&pwm4 0 25000 0>;
};
This tells the kernel how to control the backlight via PWM (pulse-width modulation). The kernel will expose a /sys/class/backlight/backlight/brightness control. Your userspace can then adjust brightness.

Input buttons

&gpio_keys_control {
    button-a {
        gpios = <&gpio3 RK_PC2 GPIO_ACTIVE_LOW>;
        label = "EAST";
        linux,code = <BTN_EAST>;
    };
    ...
};
This describes each physical button connected to a GPIO pin. The kernel driver gpio-keys will create input events like:

/dev/input/event0
You can then read them with libevdev, SDL, or raw read() on event device.

HOW TO INCORPORATE THIS INTO YOUR BUILT KERNEL
STEP 1 — Ensure these kernel config options are enabled
In your kernel config (make menuconfig or .config):

CONFIG_INPUT_GPIO=y
CONFIG_BACKLIGHT_CLASS_DEVICE=y
CONFIG_GPIO_PCA953X=y (if used, device specific)
CONFIG_DRM=y
CONFIG_DRM_MIPI_DSI=y
CONFIG_DRM_PANEL=y
CONFIG_DRM_PANEL_NEWVISION_NV3051D=y
The DRM_PANEL_NEWVISION_NV3051D driver supports the specific panel found on RG353P/V. 

Without these, button or backlight sections in the device tree are ignored.

STEP 2 — Generate your custom DTB
Take the upstream DTB as a baseline. You can decompile the existing stock DTB and merge in:

the backlight

the input GPIOs

the panel description

Example merge workflow:

dtc -I dtb -O dts rk3566-anbernic-rg353v.dtb > rg353v.dts
# edit rg353v.dts to include the blocks above, matching your physical pins
dtc -O dtb -o my-rg353v.dtb rg353v.dts
Then use my-rg353v.dtb as the dtb you pass to Linux at boot.

STEP 3 — Add supporting drivers to kernel
Beyond config options you must have drivers compiled in (not as modules, since initramfs may not have modules):

CONFIG_GPIO=y
CONFIG_GPIO_ROCKCHIP=y
CONFIG_INPUT=y
CONFIG_INPUT_GPIO=y
CONFIG_BACKLIGHT_PWM=y
CONFIG_BACKLIGHT_CLASS_DEVICE=y
CONFIG_DRM_PANEL_NEWVISION_NV3051D=y
These ensure the kernel actually uses the device tree blocks instead of ignoring them.

VERIFYING ON THE DEVICE
Once booted with the correct DTB and compiled kernel:

Backlight control:

cat /sys/class/backlight/backlight/brightness
echo 128 > /sys/class/backlight/backlight/brightness
You should see brightness change.

Input devices:

ls /dev/input
evtest /dev/input/eventX
Press buttons and confirm events.

Buttons in userspace

Read them in your engine via libevdev or direct reads.

SUMMARY — What You Need to Do
Copy or merge the RG353V device tree from upstream into your build. This includes backlight, button GPIOs, and panel definitions. 

Enable kernel drivers for gfx panel, backlight PWM, gpio‑keys, and input.

Build kernel with these configs and your DTB, then boot with it.

Test with sysfs and evdev to confirm buttons and brightness.

This is not optional for device input/backlight — it’s how Linux works on embedded hardware.

If you want, I can give you a patch‑ready DTB snippet tailored to your kernel version and exactly the buttons you care about (plus joystick analog input via ADC), ready to drop into your build. Just tell me your kernel version.

You said:
Explain to me the device tree syntax
ChatGPT said:
Perfect — this is one of the key skills for working with any ARM/Linux embedded system. Device trees are literally the language the kernel uses to understand the hardware without hardcoding it. Once you know the syntax, you’ll be able to read, modify, or create trees for any SoC, including RG353V.

I’ll break it down step by step, with examples from your RG353V context.

1. Device Tree Structure: Nodes and Properties
A device tree is a hierarchical tree of nodes, where:

Each node represents a piece of hardware (SoC, GPIO controller, display, button, etc.)

Each node has properties, which are key/value pairs telling the kernel how the hardware behaves

Nodes can have child nodes, forming a hierarchy

Example:

/backlight {
    compatible = "pwm-backlight";
    power-supply = <&vcc_sys>;
    pwms = <&pwm4 0 25000 0>;
};
/backlight → node name

compatible → string property (driver hint)

power-supply → phandle reference (&vcc_sys)

pwms → numeric array property (PWM device, channel, period, flags)

Syntax Rules
Node names:

name@unit-address { ... };
name is descriptive

@unit-address usually matches the hardware address (e.g., gpio@ff720000)

Optional; ignored if not used

Example:

gpio_keys@0 {
    ...
};
Properties:

property = value;
Strings: "string value"

Integers: <number>

Arrays: <1 2 3> or <&phandle1 &phandle2>

Booleans: property; (no value, just presence indicates true)

Example:

status = "okay";
Often used to enable/disable nodes

Phandles:

&foo → reference to another node in the tree
Used to link, e.g., a backlight to a regulator:

power-supply = <&vcc_sys>;
2. Example: GPIO Button Node
button-a {
    gpios = <&gpio3 RK_PC2 GPIO_ACTIVE_LOW>;
    label = "EAST";
    linux,code = <BTN_EAST>;
};
Breakdown:

gpios → array describing pin connection

&gpio3 → reference to GPIO controller node

RK_PC2 → pin identifier within that controller

GPIO_ACTIVE_LOW → logic level for “pressed”

label → human-readable name

linux,code → Linux keycode (BTN_EAST)

This is how the kernel maps physical buttons to /dev/input events.

3. Example: Backlight Node
backlight: backlight {
    compatible = "pwm-backlight";
    power-supply = <&vcc_sys>;
    pwms = <&pwm4 0 25000 0>;
};
backlight: → label for phandle references

compatible → tells kernel which driver to bind

power-supply → regulator controlling voltage

pwms → <phandle channel period flags>

&pwm4 → PWM controller node

0 → channel number

25000 → period in nanoseconds

0 → flags

Note: compatible is critical; without a matching driver, node does nothing.

4. Arrays and Numbers
<> → numeric arrays or references

Example GPIO key sequence:

gpios = <&gpio3 RK_PC2 GPIO_ACTIVE_LOW>;
Strings → "text"

Booleans → just the property name:

status;
5. Labels and Phandles
label: at the start of a node gives a phandle name

Other nodes reference it with &label

Example:

pwm4: pwm4@fe004000 {
    compatible = "rockchip,pwm";
    reg = <0xfe004000 0x1000>;
};
pwm4: → phandle

&pwm4 can be used elsewhere (backlight pwms)

6. Hierarchy / Parent-Child Relationship
Nodes can contain child nodes:

gpio_keys@0 {
    compatible = "gpio-keys";
    button-a { ... };
    button-b { ... };
};
gpio_keys@0 → controller node

button-a and button-b → children

Kernel interprets children as individual buttons

7. Status Property
Common for enabling/disabling nodes:

status = "okay";   // enable node
status = "disabled"; // disable node
If a driver sees status = "disabled", it ignores the node entirely.

8. Real RG353V Example
Simplified DTB snippet:

&pwm4 {
    status = "okay";
};

gpio_keys {
    button-a {
        gpios = <&gpio3 RK_PC2 GPIO_ACTIVE_LOW>;
        label = "EAST";
        linux,code = <BTN_EAST>;
    };
    button-b {
        gpios = <&gpio3 RK_PC3 GPIO_ACTIVE_LOW>;
        label = "WEST";
        linux,code = <BTN_WEST>;
    };
};
backlight: backlight {
    compatible = "pwm-backlight";
    power-supply = <&vcc_sys>;
    pwms = <&pwm4 0 25000 0>;
};
PWM controller enabled (status = "okay")

GPIO buttons defined

Backlight bound to PWM controller

Kernel parses this and exposes:

/dev/input/eventX for buttons

/sys/class/backlight/backlight/brightness for backlight

Key Takeaways
Node = hardware element

Property = hardware detail (GPIO, PWM, etc.)

Phandle (&label) = link nodes together

Label before : = unique name for referencing

Hierarchy matters: child nodes inherit / belong logically

Compatible string = kernel driver matcher

Once you understand this, modifying a device tree is just editing a structured config file — everything else is kernel interpretation.

I can also create a fully annotated RG353V device tree skeleton with backlight, buttons, analog stick, and screen panel, ready to merge with your custom kernel, so you can drop it into your initramfs build.

Do you want me to do that next?

You said:
So how do I get the drivers?
ChatGPT said:
Now we get into the practical part: drivers aren’t magic, they come from the kernel. On the RG353V / RK3566, “getting drivers” is really “make sure the kernel you build includes the right support for each piece of hardware.”

Let me break this down step by step, no fluff.

1. Identify What Drivers You Actually Need
For RG353V, to get input + backlight + display + GPU:

Subsystem	Driver Source	Notes
GPIO keys (buttons)	drivers/input/keyboard/gpio-keys.c	Generic, mainline kernel, just enable in config
PWM backlight	drivers/backlight/pwm-backlight.c	Mainline kernel; link to your device tree
Display panel	drivers/gpu/drm/panel	Specific for panel, e.g., drm_panel_newvision_nv3051d.c in Rockchip BSP
GPU / GLES	Panfrost (open source) or Mali proprietary blobs	Panfrost: mainline; Mali: vendor-provided; you pick one
Audio (optional)	ALSA, I2S driver	Needed for sound, also tied to device tree
Power regulators	drivers/regulator	Needed for backlight / other peripherals
Key principle: the driver exists in the kernel source tree, either mainline or vendor BSP. You do not usually download “binary blobs” except for Mali GPU if you go that route.

2. Mainline Kernel vs Vendor BSP
Mainline Kernel
Open source, available at kernel.org or Armbian/Buildroot forks

Many drivers included

Often requires Panfrost for GPU

Good for long-term maintainability

Rockchip BSP
Vendor kernel for RK3566 (Anbernic uses it for RG353V)

Usually includes:

DRM panel drivers for your exact screen

Mali GPU blobs (binary)

Backlight / GPIO fixes

Pros: works out-of-the-box

Cons: often outdated, messy code, hard to upgrade

Rule: For fastest proof-of-concept, start with BSP kernel, then optionally switch to mainline once you understand the tree.

3. Getting the Drivers (Practical Steps)
Download the BSP / kernel source

Official Rockchip repo (example):

git clone https://github.com/rockchip-linux/kernel.git -b rockchip-6.1
cd kernel
Contains all device drivers as C source files in drivers/

Contains device trees in arch/arm64/boot/dts/rockchip/

Panel + backlight + GPIO keys already defined

Select the drivers in kernel config

make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- menuconfig
Key options:

Device Drivers  --->
    GPIO Support  --->
        [*] GPIO Support
        [*] GPIO Keys
    Backlight  --->
        [*] PWM Backlight
    Graphics support --->
        [*] DRM
        [*] DRM Panel
        [*] DRM Panel Newvision NV3051D
    Sound  --->
        [*] ALSA
[M] = module, [ * ] = built-in (use built-in for initramfs PID1)

Built-in ensures drivers are present before rootfs is mounted

Compile the kernel

make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- Image dtbs -j$(nproc)
Image = kernel image

dtbs/ = compiled device trees

All drivers will be included if built-in, or as modules if you prefer

Verify drivers exist

After build:

find . -name '*.ko'         # modules
grep -r "gpio-keys" .       # source files
grep -r "pwm-backlight" .
You can inspect .config to ensure drivers are enabled:

grep GPIO_KEYS .config
grep PWM_BACKLIGHT .config
4. GPU Drivers (Mali or Panfrost)
Panfrost: open source; built into kernel as DRM driver

Mali proprietary: usually shipped as .ko module + user-space blobs (libmali.so)

Decide early; you already have EGL/GLES working in userspace code, so pick the one supported by your kernel/device tree.

5. How This Ties to Your Initramfs
Your init binary (the triangle program) talks to /dev/dri/card0 (GPU), /dev/input/eventX (buttons), /sys/class/backlight/backlight/brightness (backlight)

Drivers must exist in kernel or modules for these devices to appear

Device tree tells kernel where the hardware lives, driver enables functionality

TL;DR: “Getting the drivers”
Step 1: Grab Rockchip BSP kernel (or mainline kernel + Panfrost patches)

Step 2: Enable drivers in .config (GPIO keys, PWM backlight, DRM panel, GPU)

Step 3: Compile kernel + DTB

Step 4: Boot your initramfs — /dev/input, /dev/dri, and /sys/class/backlight should exist

Step 5: Userspace can now read buttons and control backlight

You don’t download drivers separately. On Linux/ARM, the kernel tree is the driver source.

I can make a ready-to-build kernel config for the RG353V, with all required drivers built-in for backlight, buttons, and panel, optimized for your barebones initramfs + GLES triangle setup.

