/*
 * triangle_fb.c - Framebuffer Triangle Demo for RG353V
 * 
 * This is a minimal game engine demo that:
 * 1. Opens the Linux framebuffer device
 * 2. Draws a spinning triangle using software rendering
 * 3. Runs as PID 1 (init process)
 * 
 * No external libraries required - pure Linux syscalls!
 * 
 * Build: aarch64-linux-gnu-gcc -static -O2 -o triangle triangle_fb.c -lm
 */

#include <stdint.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <fcntl.h>
#include <unistd.h>
#include <math.h>
#include <string.h>
#include <time.h>

/* Syscall wrappers for standalone operation */
static inline long syscall3(long n, long a1, long a2, long a3) {
    register long x0 __asm__("x0") = a1;
    register long x1 __asm__("x1") = a2;
    register long x2 __asm__("x2") = a3;
    register long x8 __asm__("x8") = n;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory");
    return x0;
}

/* Framebuffer info */
static int fb_fd = -1;
static uint32_t *framebuffer = NULL;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static int screen_width = 0;
static int screen_height = 0;
static int screen_stride = 0;

/* Colors (ARGB8888) */
#define COLOR_BLACK   0xFF000000
#define COLOR_RED     0xFFFF0000
#define COLOR_GREEN   0xFF00FF00
#define COLOR_BLUE    0xFF0000FF
#define COLOR_WHITE   0xFFFFFFFF
#define COLOR_YELLOW  0xFFFFFF00
#define COLOR_CYAN    0xFF00FFFF
#define COLOR_MAGENTA 0xFFFF00FF

/* Simple putpixel */
static inline void putpixel(int x, int y, uint32_t color) {
    if (x >= 0 && x < screen_width && y >= 0 && y < screen_height) {
        framebuffer[y * (screen_stride / 4) + x] = color;
    }
}

/* Clear screen */
static void clear_screen(uint32_t color) {
    for (int y = 0; y < screen_height; y++) {
        for (int x = 0; x < screen_width; x++) {
            putpixel(x, y, color);
        }
    }
}

/* Draw line using Bresenham's algorithm */
static void draw_line(int x0, int y0, int x1, int y1, uint32_t color) {
    int dx = x1 - x0;
    int dy = y1 - y0;
    int sx = (dx > 0) ? 1 : -1;
    int sy = (dy > 0) ? 1 : -1;
    dx = (dx > 0) ? dx : -dx;
    dy = (dy > 0) ? dy : -dy;
    
    int err = dx - dy;
    
    while (1) {
        putpixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx) { err += dx; y0 += sy; }
    }
}

/* Fill triangle using scanline algorithm */
static void fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color) {
    /* Sort vertices by y coordinate */
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y0 > y2) { int t = y0; y0 = y2; y2 = t; t = x0; x0 = x2; x2 = t; }
    if (y1 > y2) { int t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    
    int total_height = y2 - y0;
    if (total_height == 0) return;
    
    for (int y = y0; y <= y2; y++) {
        int second_half = (y > y1) || (y1 == y0);
        int segment_height = second_half ? (y2 - y1) : (y1 - y0);
        if (segment_height == 0) segment_height = 1;
        
        float alpha = (float)(y - y0) / total_height;
        float beta = second_half ? 
            (float)(y - y1) / segment_height :
            (float)(y - y0) / segment_height;
        
        int ax = x0 + (int)((x2 - x0) * alpha);
        int bx = second_half ?
            x1 + (int)((x2 - x1) * beta) :
            x0 + (int)((x1 - x0) * beta);
        
        if (ax > bx) { int t = ax; ax = bx; bx = t; }
        
        for (int x = ax; x <= bx; x++) {
            putpixel(x, y, color);
        }
    }
}

/* Draw a spinning triangle */
static void draw_spinning_triangle(float angle) {
    int cx = screen_width / 2;
    int cy = screen_height / 2;
    int radius = (screen_width < screen_height ? screen_width : screen_height) / 3;
    
    /* Calculate triangle vertices */
    float a0 = angle;
    float a1 = angle + 2.0944f; /* 120 degrees */
    float a2 = angle + 4.1888f; /* 240 degrees */
    
    int x0 = cx + (int)(cosf(a0) * radius);
    int y0 = cy + (int)(sinf(a0) * radius);
    int x1 = cx + (int)(cosf(a1) * radius);
    int y1 = cy + (int)(sinf(a1) * radius);
    int x2 = cx + (int)(cosf(a2) * radius);
    int y2 = cy + (int)(sinf(a2) * radius);
    
    /* Fill triangle with gradient-like effect using multiple colors */
    fill_triangle(x0, y0, x1, y1, x2, y2, COLOR_RED);
    
    /* Draw triangle outline */
    draw_line(x0, y0, x1, y1, COLOR_WHITE);
    draw_line(x1, y1, x2, y2, COLOR_WHITE);
    draw_line(x2, y2, x0, y0, COLOR_WHITE);
    
    /* Draw center point */
    for (int dy = -3; dy <= 3; dy++) {
        for (int dx = -3; dx <= 3; dx++) {
            if (dx*dx + dy*dy <= 9) {
                putpixel(cx + dx, cy + dy, COLOR_YELLOW);
            }
        }
    }
}

/* Simple text rendering (8x8 bitmap font for basic chars) */
static const uint8_t font_8x8[128][8] = {
    ['R'] = {0x7C, 0x42, 0x42, 0x7C, 0x48, 0x44, 0x42, 0x00},
    ['G'] = {0x3C, 0x42, 0x40, 0x4E, 0x42, 0x42, 0x3C, 0x00},
    ['3'] = {0x3C, 0x42, 0x02, 0x1C, 0x02, 0x42, 0x3C, 0x00},
    ['5'] = {0x7E, 0x40, 0x40, 0x7C, 0x02, 0x42, 0x3C, 0x00},
    ['V'] = {0x42, 0x42, 0x42, 0x42, 0x42, 0x24, 0x18, 0x00},
    [' '] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    ['L'] = {0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7E, 0x00},
    ['I'] = {0x3E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x3E, 0x00},
    ['N'] = {0x42, 0x62, 0x52, 0x4A, 0x46, 0x42, 0x42, 0x00},
    ['U'] = {0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3C, 0x00},
    ['X'] = {0x42, 0x42, 0x24, 0x18, 0x24, 0x42, 0x42, 0x00},
};

static void draw_char(int x, int y, char c, uint32_t color, int scale) {
    if (c < 0 || c > 127) return;
    const uint8_t *glyph = font_8x8[(int)c];
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            if (glyph[row] & (0x80 >> col)) {
                for (int sy = 0; sy < scale; sy++) {
                    for (int sx = 0; sx < scale; sx++) {
                        putpixel(x + col * scale + sx, y + row * scale + sy, color);
                    }
                }
            }
        }
    }
}

static void draw_text(int x, int y, const char *text, uint32_t color, int scale) {
    while (*text) {
        draw_char(x, y, *text, color, scale);
        x += 8 * scale;
        text++;
    }
}

/* Initialize framebuffer */
static int init_framebuffer(void) {
    /* Try different framebuffer devices */
    const char *fb_devices[] = {"/dev/fb0", "/dev/graphics/fb0", NULL};
    
    for (int i = 0; fb_devices[i]; i++) {
        fb_fd = open(fb_devices[i], O_RDWR);
        if (fb_fd >= 0) break;
    }
    
    if (fb_fd < 0) {
        /* No framebuffer available - write to console instead */
        const char msg[] = "No framebuffer device found - running in console mode\n";
        write(1, msg, sizeof(msg) - 1);
        return -1;
    }
    
    /* Get screen info */
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        const char msg[] = "Failed to get screen info\n";
        write(1, msg, sizeof(msg) - 1);
        close(fb_fd);
        return -1;
    }
    
    if (ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        const char msg[] = "Failed to get fixed screen info\n";
        write(1, msg, sizeof(msg) - 1);
        close(fb_fd);
        return -1;
    }
    
    screen_width = vinfo.xres;
    screen_height = vinfo.yres;
    screen_stride = finfo.line_length;
    
    /* Print screen info */
    char buf[128];
    int len = 0;
    buf[len++] = 'S'; buf[len++] = 'c'; buf[len++] = 'r'; buf[len++] = 'e';
    buf[len++] = 'e'; buf[len++] = 'n'; buf[len++] = ':'; buf[len++] = ' ';
    /* Add width */
    int w = screen_width;
    char digits[10];
    int d = 0;
    do { digits[d++] = '0' + (w % 10); w /= 10; } while (w > 0);
    while (d > 0) buf[len++] = digits[--d];
    buf[len++] = 'x';
    /* Add height */
    int h = screen_height;
    d = 0;
    do { digits[d++] = '0' + (h % 10); h /= 10; } while (h > 0);
    while (d > 0) buf[len++] = digits[--d];
    buf[len++] = '\n';
    write(1, buf, len);
    
    /* Map framebuffer to memory */
    size_t fb_size = finfo.smem_len;
    framebuffer = mmap(NULL, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    
    if (framebuffer == MAP_FAILED) {
        const char msg[] = "Failed to mmap framebuffer\n";
        write(1, msg, sizeof(msg) - 1);
        close(fb_fd);
        return -1;
    }
    
    return 0;
}

/* Nanosleep wrapper */
static void msleep(int ms) {
    struct timespec ts = {
        .tv_sec = ms / 1000,
        .tv_nsec = (ms % 1000) * 1000000
    };
    nanosleep(&ts, NULL);
}

/* Main game loop */
static void game_loop(void) {
    float angle = 0.0f;
    int frame = 0;
    
    const char msg[] = "Starting game loop...\n";
    write(1, msg, sizeof(msg) - 1);
    
    while (1) {
        /* Clear to dark blue background */
        clear_screen(0xFF000033);
        
        /* Draw title */
        draw_text(screen_width / 2 - 100, 20, "RG353V LINUX", COLOR_WHITE, 3);
        
        /* Draw spinning triangle */
        draw_spinning_triangle(angle);
        
        /* Update angle */
        angle += 0.05f;
        if (angle > 6.28318f) angle -= 6.28318f;
        
        /* Frame counter (every 60 frames ~ 1 second) */
        frame++;
        
        /* ~30 FPS */
        msleep(33);
    }
}

/* Console fallback - just print messages */
static void console_loop(void) {
    const char banner[] = 
        "\n"
        "====================================\n"
        "  RG353V Minimal Linux - Running!  \n"
        "====================================\n"
        "\n"
        "No framebuffer available.\n"
        "On real hardware, a spinning triangle would be displayed.\n"
        "\n"
        "System is running. Press Ctrl+A then X to exit QEMU.\n"
        "\n";
    write(1, banner, sizeof(banner) - 1);
    
    int count = 0;
    while (1) {
        char msg[64];
        int len = 0;
        msg[len++] = '[';
        /* Add counter */
        int c = count;
        char digits[10];
        int d = 0;
        do { digits[d++] = '0' + (c % 10); c /= 10; } while (c > 0);
        while (d > 0) msg[len++] = digits[--d];
        msg[len++] = ']';
        msg[len++] = ' ';
        msg[len++] = 'H';
        msg[len++] = 'e';
        msg[len++] = 'a';
        msg[len++] = 'r';
        msg[len++] = 't';
        msg[len++] = 'b';
        msg[len++] = 'e';
        msg[len++] = 'a';
        msg[len++] = 't';
        msg[len++] = '.';
        msg[len++] = '.';
        msg[len++] = '.';
        msg[len++] = '\n';
        write(1, msg, len);
        
        count++;
        msleep(1000);
    }
}

/* Entry point - this IS init (PID 1) */
int main(int argc, char *argv[]) {
    const char banner[] = 
        "\n"
        "================================\n"
        "  RG353V Triangle Game Engine  \n"
        "================================\n"
        "\n";
    write(1, banner, sizeof(banner) - 1);
    
    /* Try to initialize framebuffer */
    if (init_framebuffer() == 0) {
        const char msg[] = "Framebuffer initialized!\n";
        write(1, msg, sizeof(msg) - 1);
        game_loop();
    } else {
        /* Fall back to console output */
        console_loop();
    }
    
    /* Never reached */
    return 0;
}
