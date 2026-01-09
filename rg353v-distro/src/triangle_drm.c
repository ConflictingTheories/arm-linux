/*
 * triangle_fb.c - Framebuffer/DRM Triangle Demo for RG353V
 * 
 * This is a minimal game engine demo that:
 * 1. Tries DRM/KMS first (for QEMU virtio-gpu and modern systems)
 * 2. Falls back to Linux framebuffer (/dev/fb0)
 * 3. Falls back to console output if no graphics available
 * 
 * No external libraries required - pure Linux syscalls!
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
#include <dirent.h>

/* DRM headers - minimal definitions to avoid dependency */
#define DRM_IOCTL_BASE 'd'
#define DRM_IOCTL_MODE_GETRESOURCES    0xA0
#define DRM_IOCTL_MODE_GETCRTC         0xA1
#define DRM_IOCTL_MODE_GETCONNECTOR    0xA7
#define DRM_IOCTL_MODE_GETENCODER      0xA6
#define DRM_IOCTL_MODE_CREATE_DUMB     0xB2
#define DRM_IOCTL_MODE_MAP_DUMB        0xB3
#define DRM_IOCTL_MODE_ADDFB           0xAE
#define DRM_IOCTL_MODE_SETCRTC         0xA2
#define DRM_IOCTL_MODE_DESTROY_DUMB    0xB4

#define DRM_IO(nr)          _IO(DRM_IOCTL_BASE, nr)
#define DRM_IOR(nr, type)   _IOR(DRM_IOCTL_BASE, nr, type)
#define DRM_IOW(nr, type)   _IOW(DRM_IOCTL_BASE, nr, type)
#define DRM_IOWR(nr, type)  _IOWR(DRM_IOCTL_BASE, nr, type)

struct drm_mode_card_res {
    uint64_t fb_id_ptr;
    uint64_t crtc_id_ptr;
    uint64_t connector_id_ptr;
    uint64_t encoder_id_ptr;
    uint32_t count_fbs;
    uint32_t count_crtcs;
    uint32_t count_connectors;
    uint32_t count_encoders;
    uint32_t min_width, max_width;
    uint32_t min_height, max_height;
};

struct drm_mode_modeinfo {
    uint32_t clock;
    uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
    uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
    uint32_t vrefresh;
    uint32_t flags;
    uint32_t type;
    char name[32];
};

struct drm_mode_get_connector {
    uint64_t encoders_ptr;
    uint64_t modes_ptr;
    uint64_t props_ptr;
    uint64_t prop_values_ptr;
    uint32_t count_modes;
    uint32_t count_props;
    uint32_t count_encoders;
    uint32_t encoder_id;
    uint32_t connector_id;
    uint32_t connector_type;
    uint32_t connector_type_id;
    uint32_t connection;
    uint32_t mm_width, mm_height;
    uint32_t subpixel;
    uint32_t pad;
};

struct drm_mode_create_dumb {
    uint32_t height;
    uint32_t width;
    uint32_t bpp;
    uint32_t flags;
    uint32_t handle;
    uint32_t pitch;
    uint64_t size;
};

struct drm_mode_map_dumb {
    uint32_t handle;
    uint32_t pad;
    uint64_t offset;
};

struct drm_mode_fb_cmd {
    uint32_t fb_id;
    uint32_t width, height;
    uint32_t pitch;
    uint32_t bpp;
    uint32_t depth;
    uint32_t handle;
};

struct drm_mode_crtc {
    uint64_t set_connectors_ptr;
    uint32_t count_connectors;
    uint32_t crtc_id;
    uint32_t fb_id;
    uint32_t x, y;
    uint32_t gamma_size;
    uint32_t mode_valid;
    struct drm_mode_modeinfo mode;
};

struct drm_mode_get_encoder {
    uint32_t encoder_id;
    uint32_t encoder_type;
    uint32_t crtc_id;
    uint32_t possible_crtcs;
    uint32_t possible_clones;
};

struct drm_mode_destroy_dumb {
    uint32_t handle;
};

/* Graphics state */
static int drm_fd = -1;
static int fb_fd = -1;
static uint32_t *framebuffer = NULL;
static int screen_width = 0;
static int screen_height = 0;
static int screen_stride = 0;
static size_t fb_size = 0;
static int using_drm = 0;

/* DRM state */
static uint32_t drm_fb_id = 0;
static uint32_t drm_crtc_id = 0;
static uint32_t drm_connector_id = 0;
static uint32_t drm_handle = 0;

/* Colors (ARGB8888 / XRGB8888) */
#define COLOR_BLACK   0xFF000000
#define COLOR_RED     0xFFFF0000
#define COLOR_GREEN   0xFF00FF00
#define COLOR_BLUE    0xFF0000FF
#define COLOR_WHITE   0xFFFFFFFF
#define COLOR_YELLOW  0xFFFFFF00
#define COLOR_CYAN    0xFF00FFFF
#define COLOR_MAGENTA 0xFFFF00FF
#define COLOR_DARK_BLUE 0xFF000033

/* Simple putpixel */
static inline void putpixel(int x, int y, uint32_t color) {
    if (x >= 0 && x < screen_width && y >= 0 && y < screen_height) {
        framebuffer[y * (screen_stride / 4) + x] = color;
    }
}

/* Clear screen */
static void clear_screen(uint32_t color) {
    for (int i = 0; i < (int)(fb_size / 4); i++) {
        framebuffer[i] = color;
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
    
    /* Fill triangle */
    fill_triangle(x0, y0, x1, y1, x2, y2, COLOR_RED);
    
    /* Draw triangle outline */
    draw_line(x0, y0, x1, y1, COLOR_WHITE);
    draw_line(x1, y1, x2, y2, COLOR_WHITE);
    draw_line(x2, y2, x0, y0, COLOR_WHITE);
    
    /* Draw center point */
    for (int dy = -5; dy <= 5; dy++) {
        for (int dx = -5; dx <= 5; dx++) {
            if (dx*dx + dy*dy <= 25) {
                putpixel(cx + dx, cy + dy, COLOR_YELLOW);
            }
        }
    }
}

/* Simple 8x8 font for text */
static void draw_text_simple(int x, int y, const char *text, uint32_t color) {
    /* Just draw colored blocks for each character position */
    int pos = 0;
    while (*text) {
        if (*text != ' ') {
            for (int dy = 0; dy < 16; dy++) {
                for (int dx = 0; dx < 12; dx++) {
                    putpixel(x + pos * 14 + dx, y + dy, color);
                }
            }
        }
        pos++;
        text++;
    }
}

/* Initialize DRM (for QEMU virtio-gpu) */
static int init_drm(void) {
    const char *drm_devices[] = {
        "/dev/dri/card0",
        "/dev/dri/card1",
        NULL
    };
    
    for (int i = 0; drm_devices[i]; i++) {
        drm_fd = open(drm_devices[i], O_RDWR);
        if (drm_fd >= 0) {
            const char msg[] = "Opened DRM device: ";
            write(1, msg, sizeof(msg) - 1);
            write(1, drm_devices[i], strlen(drm_devices[i]));
            write(1, "\n", 1);
            break;
        }
    }
    
    if (drm_fd < 0) {
        return -1;
    }
    
    /* Get resources */
    struct drm_mode_card_res res = {0};
    if (ioctl(drm_fd, DRM_IOWR(0xA0, struct drm_mode_card_res), &res) < 0) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    
    if (res.count_connectors == 0 || res.count_crtcs == 0) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    
    /* Allocate arrays */
    uint32_t *connectors = (uint32_t *)__builtin_alloca(res.count_connectors * sizeof(uint32_t));
    uint32_t *crtcs = (uint32_t *)__builtin_alloca(res.count_crtcs * sizeof(uint32_t));
    uint32_t *encoders = (uint32_t *)__builtin_alloca(res.count_encoders * sizeof(uint32_t));
    
    res.connector_id_ptr = (uint64_t)connectors;
    res.crtc_id_ptr = (uint64_t)crtcs;
    res.encoder_id_ptr = (uint64_t)encoders;
    
    if (ioctl(drm_fd, DRM_IOWR(0xA0, struct drm_mode_card_res), &res) < 0) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    
    /* Find a connected connector */
    struct drm_mode_get_connector conn = {0};
    struct drm_mode_modeinfo mode = {0};
    int found = 0;
    
    for (uint32_t i = 0; i < res.count_connectors && !found; i++) {
        memset(&conn, 0, sizeof(conn));
        conn.connector_id = connectors[i];
        
        if (ioctl(drm_fd, DRM_IOWR(0xA7, struct drm_mode_get_connector), &conn) < 0) {
            continue;
        }
        
        if (conn.connection != 1 || conn.count_modes == 0) {
            continue;
        }
        
        /* Get modes */
        struct drm_mode_modeinfo *modes = (struct drm_mode_modeinfo *)
            __builtin_alloca(conn.count_modes * sizeof(struct drm_mode_modeinfo));
        conn.modes_ptr = (uint64_t)modes;
        
        if (ioctl(drm_fd, DRM_IOWR(0xA7, struct drm_mode_get_connector), &conn) < 0) {
            continue;
        }
        
        /* Use first mode */
        mode = modes[0];
        drm_connector_id = conn.connector_id;
        found = 1;
        
        char buf[64];
        int len = 0;
        buf[len++] = 'M'; buf[len++] = 'o'; buf[len++] = 'd'; buf[len++] = 'e';
        buf[len++] = ':'; buf[len++] = ' ';
        int w = mode.hdisplay;
        char digits[10];
        int d = 0;
        do { digits[d++] = '0' + (w % 10); w /= 10; } while (w > 0);
        while (d > 0) buf[len++] = digits[--d];
        buf[len++] = 'x';
        int h = mode.vdisplay;
        d = 0;
        do { digits[d++] = '0' + (h % 10); h /= 10; } while (h > 0);
        while (d > 0) buf[len++] = digits[--d];
        buf[len++] = '\n';
        write(1, buf, len);
    }
    
    if (!found) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    
    /* Get encoder and CRTC */
    struct drm_mode_get_encoder enc = {0};
    enc.encoder_id = conn.encoder_id;
    if (ioctl(drm_fd, DRM_IOWR(0xA6, struct drm_mode_get_encoder), &enc) < 0) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    drm_crtc_id = enc.crtc_id ? enc.crtc_id : crtcs[0];
    
    screen_width = mode.hdisplay;
    screen_height = mode.vdisplay;
    
    /* Create dumb buffer */
    struct drm_mode_create_dumb create = {0};
    create.width = screen_width;
    create.height = screen_height;
    create.bpp = 32;
    
    if (ioctl(drm_fd, DRM_IOWR(0xB2, struct drm_mode_create_dumb), &create) < 0) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    
    drm_handle = create.handle;
    screen_stride = create.pitch;
    fb_size = create.size;
    
    /* Create framebuffer */
    struct drm_mode_fb_cmd fb_cmd = {0};
    fb_cmd.width = screen_width;
    fb_cmd.height = screen_height;
    fb_cmd.pitch = screen_stride;
    fb_cmd.bpp = 32;
    fb_cmd.depth = 24;
    fb_cmd.handle = drm_handle;
    
    if (ioctl(drm_fd, DRM_IOWR(0xAE, struct drm_mode_fb_cmd), &fb_cmd) < 0) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    drm_fb_id = fb_cmd.fb_id;
    
    /* Map buffer */
    struct drm_mode_map_dumb map = {0};
    map.handle = drm_handle;
    
    if (ioctl(drm_fd, DRM_IOWR(0xB3, struct drm_mode_map_dumb), &map) < 0) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    
    framebuffer = mmap(NULL, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd, map.offset);
    if (framebuffer == MAP_FAILED) {
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    
    /* Set CRTC */
    struct drm_mode_crtc crtc = {0};
    crtc.crtc_id = drm_crtc_id;
    crtc.fb_id = drm_fb_id;
    crtc.set_connectors_ptr = (uint64_t)&drm_connector_id;
    crtc.count_connectors = 1;
    crtc.mode = mode;
    crtc.mode_valid = 1;
    
    if (ioctl(drm_fd, DRM_IOWR(0xA2, struct drm_mode_crtc), &crtc) < 0) {
        munmap(framebuffer, fb_size);
        close(drm_fd);
        drm_fd = -1;
        return -1;
    }
    
    using_drm = 1;
    return 0;
}

/* Initialize Linux framebuffer (legacy) */
static int init_framebuffer(void) {
    const char *fb_devices[] = {"/dev/fb0", "/dev/graphics/fb0", NULL};
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    
    for (int i = 0; fb_devices[i]; i++) {
        fb_fd = open(fb_devices[i], O_RDWR);
        if (fb_fd >= 0) {
            const char msg[] = "Opened framebuffer: ";
            write(1, msg, sizeof(msg) - 1);
            write(1, fb_devices[i], strlen(fb_devices[i]));
            write(1, "\n", 1);
            break;
        }
    }
    
    if (fb_fd < 0) {
        return -1;
    }
    
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        close(fb_fd);
        fb_fd = -1;
        return -1;
    }
    
    if (ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        close(fb_fd);
        fb_fd = -1;
        return -1;
    }
    
    screen_width = vinfo.xres;
    screen_height = vinfo.yres;
    screen_stride = finfo.line_length;
    fb_size = finfo.smem_len;
    
    framebuffer = mmap(NULL, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (framebuffer == MAP_FAILED) {
        close(fb_fd);
        fb_fd = -1;
        return -1;
    }
    
    using_drm = 0;
    return 0;
}

/* Initialize graphics (try DRM first, then framebuffer) */
static int init_graphics(void) {
    const char msg1[] = "Initializing graphics...\n";
    write(1, msg1, sizeof(msg1) - 1);
    
    /* Try DRM first (for QEMU virtio-gpu) */
    if (init_drm() == 0) {
        const char msg[] = "Using DRM/KMS graphics\n";
        write(1, msg, sizeof(msg) - 1);
        return 0;
    }
    
    /* Fall back to framebuffer */
    if (init_framebuffer() == 0) {
        const char msg[] = "Using Linux framebuffer\n";
        write(1, msg, sizeof(msg) - 1);
        return 0;
    }
    
    return -1;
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
    
    char buf[64];
    int len = 0;
    buf[len++] = 'S'; buf[len++] = 'c'; buf[len++] = 'r'; buf[len++] = 'e';
    buf[len++] = 'e'; buf[len++] = 'n'; buf[len++] = ':'; buf[len++] = ' ';
    int w = screen_width;
    char digits[10];
    int d = 0;
    do { digits[d++] = '0' + (w % 10); w /= 10; } while (w > 0);
    while (d > 0) buf[len++] = digits[--d];
    buf[len++] = 'x';
    int h = screen_height;
    d = 0;
    do { digits[d++] = '0' + (h % 10); h /= 10; } while (h > 0);
    while (d > 0) buf[len++] = digits[--d];
    buf[len++] = '\n';
    write(1, buf, len);
    
    const char msg[] = "Starting game loop...\n";
    write(1, msg, sizeof(msg) - 1);
    
    while (1) {
        /* Clear to dark blue background */
        clear_screen(COLOR_DARK_BLUE);
        
        /* Draw spinning triangle */
        draw_spinning_triangle(angle);
        
        /* Draw simple title bar */
        for (int y = 10; y < 40; y++) {
            for (int x = 10; x < screen_width - 10; x++) {
                putpixel(x, y, COLOR_DARK_BLUE);
            }
        }
        draw_text_simple(20, 15, "RG353V LINUX", COLOR_WHITE);
        
        /* Update angle */
        angle += 0.05f;
        if (angle > 6.28318f) angle -= 6.28318f;
        
        /* Print frame count periodically */
        frame++;
        if (frame % 30 == 0) {
            char fbuf[32];
            int flen = 0;
            fbuf[flen++] = 'F'; fbuf[flen++] = 'r'; fbuf[flen++] = 'a';
            fbuf[flen++] = 'm'; fbuf[flen++] = 'e'; fbuf[flen++] = ' ';
            int f = frame;
            d = 0;
            do { digits[d++] = '0' + (f % 10); f /= 10; } while (f > 0);
            while (d > 0) fbuf[flen++] = digits[--d];
            fbuf[flen++] = '\n';
            write(1, fbuf, flen);
        }
        
        /* ~30 FPS */
        msleep(33);
    }
}

/* Console fallback */
static void console_loop(void) {
    const char banner[] = 
        "\n"
        "====================================\n"
        "  RG353V Minimal Linux - Running!  \n"
        "====================================\n"
        "\n"
        "No graphics device available.\n"
        "Tried: DRM (/dev/dri/card0) and Framebuffer (/dev/fb0)\n"
        "\n"
        "On real RG353V hardware, a spinning triangle would be displayed.\n"
        "\n"
        "System is running. Press Ctrl+A then X to exit QEMU.\n"
        "\n";
    write(1, banner, sizeof(banner) - 1);
    
    int count = 0;
    while (1) {
        char msg[64];
        int len = 0;
        msg[len++] = '[';
        int c = count;
        char digits[10];
        int d = 0;
        if (c == 0) {
            msg[len++] = '0';
        } else {
            do { digits[d++] = '0' + (c % 10); c /= 10; } while (c > 0);
            while (d > 0) msg[len++] = digits[--d];
        }
        msg[len++] = ']';
        msg[len++] = ' ';
        msg[len++] = 'H'; msg[len++] = 'e'; msg[len++] = 'a'; msg[len++] = 'r';
        msg[len++] = 't'; msg[len++] = 'b'; msg[len++] = 'e'; msg[len++] = 'a';
        msg[len++] = 't'; msg[len++] = '.'; msg[len++] = '.'; msg[len++] = '.';
        msg[len++] = '\n';
        write(1, msg, len);
        
        count++;
        msleep(1000);
    }
}

/* Entry point */
int main(int argc, char *argv[]) {
    const char banner[] = 
        "\n"
        "================================\n"
        "  RG353V Triangle Game Engine  \n"
        "================================\n"
        "\n";
    write(1, banner, sizeof(banner) - 1);
    
    if (init_graphics() == 0) {
        game_loop();
    } else {
        console_loop();
    }
    
    return 0;
}
