#!/bin/sh
# Debug init script for RG353V
# This runs BusyBox init with a shell for debugging
# The game engine runs in the background

# Mount essential filesystems
mount -t proc proc /proc 2>/dev/null
mount -t sysfs sysfs /sys 2>/dev/null
mount -t devtmpfs devtmpfs /dev 2>/dev/null

# Create necessary directories
mkdir -p /dev/pts /dev/shm /dev/dri /dev/input /run /tmp

# Mount devpts for pseudo-terminals
mount -t devpts devpts /dev/pts 2>/dev/null

# Set up hostname
hostname rg353v

# Display banner
clear 2>/dev/null
cat << 'EOF'

  ____   ____ _____ ____  _______     __
 |  _ \ / ___|___ /| ___||___ /\ \   / /
 | |_) | |  _  |_ \|___ \  |_ \ \ \ / / 
 |  _ <| |_| |___) |___) |___) | \ V /  
 |_| \_\\____|____/|____/|____/   \_/   
                                        
       DEBUG MODE - Linux Console
       
EOF

echo "=== System Information ==="
echo "Kernel: $(uname -r)"
echo "Architecture: $(uname -m)"
echo ""

# Check for graphics devices
echo "=== Graphics Devices ==="
if [ -e /dev/dri/card0 ]; then
    echo "DRM: /dev/dri/card0 available"
    ls -la /dev/dri/
else
    echo "DRM: Not available"
fi

if [ -e /dev/fb0 ]; then
    echo "Framebuffer: /dev/fb0 available"
else
    echo "Framebuffer: Not available"
fi
echo ""

# Check for input devices
echo "=== Input Devices ==="
ls -la /dev/input/ 2>/dev/null || echo "No input devices found"
echo ""

# Option to run game engine or drop to shell
echo "=== Options ==="
echo "1) Run triangle demo (game engine)"
echo "2) Drop to shell"
echo ""
echo -n "Select [1/2, default=2]: "

# Read with timeout - default to shell if no input
read -t 5 choice

case "$choice" in
    1)
        echo "Starting triangle demo..."
        exec /game
        ;;
    *)
        echo ""
        echo "Dropping to debug shell..."
        echo "Type 'exit' to restart init, '/game' to run game engine"
        echo ""
        exec /bin/sh
        ;;
esac
