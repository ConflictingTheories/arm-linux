/* Minimal OpenGL ES 2.0 Triangle for RG353V
 * Uses EGL + GBM + DRM/KMS for direct framebuffer rendering
 * No X11, no Wayland - pure console graphics
 * 
 * This is designed to be linked with libc for simplicity,
 * as graphics libraries require it.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <xf86drm.h>
#include <xf86drmMode.h>
#include <gbm.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

/* Vertex shader - simple passthrough */
static const char *vertex_shader_src =
    "attribute vec2 pos;\n"
    "attribute vec3 color;\n"
    "varying vec3 v_color;\n"
    "void main() {\n"
    "    gl_Position = vec4(pos, 0.0, 1.0);\n"
    "    v_color = color;\n"
    "}\n";

/* Fragment shader - output interpolated color */
static const char *fragment_shader_src =
    "precision mediump float;\n"
    "varying vec3 v_color;\n"
    "void main() {\n"
    "    gl_FragColor = vec4(v_color, 1.0);\n"
    "}\n";

/* Compile a shader */
static GLuint compile_shader(GLenum type, const char *source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    
    GLint status;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (!status) {
        char log[512];
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        fprintf(stderr, "Shader compile error: %s\n", log);
        return 0;
    }
    return shader;
}

/* Create shader program */
static GLuint create_program(void) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vertex_shader_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fragment_shader_src);
    
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    
    GLint status;
    glGetProgramiv(program, GL_LINK_STATUS, &status);
    if (!status) {
        char log[512];
        glGetProgramInfoLog(program, sizeof(log), NULL, log);
        fprintf(stderr, "Program link error: %s\n", log);
        return 0;
    }
    
    glDeleteShader(vs);
    glDeleteShader(fs);
    
    return program;
}

/* DRM/KMS structures */
struct drm_fb {
    struct gbm_bo *bo;
    uint32_t fb_id;
};

static int drm_fd = -1;
static drmModeModeInfo drm_mode;
static drmModeCrtc *saved_crtc = NULL;
static uint32_t connector_id;
static uint32_t crtc_id;

static struct gbm_device *gbm_dev = NULL;
static struct gbm_surface *gbm_surf = NULL;

static EGLDisplay egl_display = EGL_NO_DISPLAY;
static EGLContext egl_context = EGL_NO_CONTEXT;
static EGLSurface egl_surface = EGL_NO_SURFACE;

static struct drm_fb *drm_fb_get(struct gbm_bo *bo);
static void drm_fb_destroy(struct gbm_bo *bo, void *data);

/* Mount essential filesystems for device access */
static void mount_filesystems(void) {
    mkdir("/proc", 0755);
    mkdir("/sys", 0755);
    mkdir("/dev", 0755);
    mkdir("/dev/dri", 0755);
    
    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
}

/* Find and open DRM device */
static int open_drm_device(void) {
    const char *cards[] = {"/dev/dri/card0", "/dev/dri/card1", NULL};
    
    for (int i = 0; cards[i]; i++) {
        drm_fd = open(cards[i], O_RDWR | O_CLOEXEC);
        if (drm_fd >= 0) {
            printf("Opened DRM device: %s\n", cards[i]);
            return 0;
        }
    }
    
    fprintf(stderr, "Failed to open any DRM device\n");
    return -1;
}

/* Initialize DRM/KMS */
static int init_drm(void) {
    if (open_drm_device() < 0) return -1;
    
    drmModeRes *resources = drmModeGetResources(drm_fd);
    if (!resources) {
        fprintf(stderr, "drmModeGetResources failed\n");
        return -1;
    }
    
    /* Find connected connector */
    drmModeConnector *connector = NULL;
    for (int i = 0; i < resources->count_connectors; i++) {
        connector = drmModeGetConnector(drm_fd, resources->connectors[i]);
        if (connector && connector->connection == DRM_MODE_CONNECTED && 
            connector->count_modes > 0) {
            connector_id = connector->connector_id;
            break;
        }
        if (connector) drmModeFreeConnector(connector);
        connector = NULL;
    }
    
    if (!connector) {
        fprintf(stderr, "No connected display found\n");
        drmModeFreeResources(resources);
        return -1;
    }
    
    printf("Found display: %dx%d\n", 
           connector->modes[0].hdisplay, 
           connector->modes[0].vdisplay);
    
    /* Use first mode */
    memcpy(&drm_mode, &connector->modes[0], sizeof(drm_mode));
    
    /* Find encoder and CRTC */
    drmModeEncoder *encoder = NULL;
    if (connector->encoder_id) {
        encoder = drmModeGetEncoder(drm_fd, connector->encoder_id);
    }
    
    if (encoder) {
        crtc_id = encoder->crtc_id;
        drmModeFreeEncoder(encoder);
    } else {
        /* Find available CRTC */
        for (int i = 0; i < resources->count_crtcs; i++) {
            if (connector->encoders) {
                for (int j = 0; j < connector->count_encoders; j++) {
                    encoder = drmModeGetEncoder(drm_fd, connector->encoders[j]);
                    if (encoder && (encoder->possible_crtcs & (1 << i))) {
                        crtc_id = resources->crtcs[i];
                        drmModeFreeEncoder(encoder);
                        break;
                    }
                    if (encoder) drmModeFreeEncoder(encoder);
                }
            }
            if (crtc_id) break;
        }
    }
    
    if (!crtc_id) {
        fprintf(stderr, "No CRTC found\n");
        drmModeFreeConnector(connector);
        drmModeFreeResources(resources);
        return -1;
    }
    
    /* Save current CRTC for restore */
    saved_crtc = drmModeGetCrtc(drm_fd, crtc_id);
    
    drmModeFreeConnector(connector);
    drmModeFreeResources(resources);
    
    return 0;
}

/* Initialize GBM */
static int init_gbm(void) {
    gbm_dev = gbm_create_device(drm_fd);
    if (!gbm_dev) {
        fprintf(stderr, "gbm_create_device failed\n");
        return -1;
    }
    
    gbm_surf = gbm_surface_create(gbm_dev,
                                   drm_mode.hdisplay, drm_mode.vdisplay,
                                   GBM_FORMAT_XRGB8888,
                                   GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
    if (!gbm_surf) {
        fprintf(stderr, "gbm_surface_create failed\n");
        return -1;
    }
    
    return 0;
}

/* Initialize EGL */
static int init_egl(void) {
    static const EGLint config_attribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 0,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_NONE
    };
    
    static const EGLint context_attribs[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE
    };
    
    egl_display = eglGetDisplay((EGLNativeDisplayType)gbm_dev);
    if (egl_display == EGL_NO_DISPLAY) {
        fprintf(stderr, "eglGetDisplay failed\n");
        return -1;
    }
    
    EGLint major, minor;
    if (!eglInitialize(egl_display, &major, &minor)) {
        fprintf(stderr, "eglInitialize failed\n");
        return -1;
    }
    
    printf("EGL version: %d.%d\n", major, minor);
    printf("EGL vendor: %s\n", eglQueryString(egl_display, EGL_VENDOR));
    
    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        fprintf(stderr, "eglBindAPI failed\n");
        return -1;
    }
    
    EGLConfig config;
    EGLint num_configs;
    if (!eglChooseConfig(egl_display, config_attribs, &config, 1, &num_configs) ||
        num_configs == 0) {
        fprintf(stderr, "eglChooseConfig failed\n");
        return -1;
    }
    
    egl_context = eglCreateContext(egl_display, config, EGL_NO_CONTEXT, context_attribs);
    if (egl_context == EGL_NO_CONTEXT) {
        fprintf(stderr, "eglCreateContext failed\n");
        return -1;
    }
    
    egl_surface = eglCreateWindowSurface(egl_display, config, 
                                          (EGLNativeWindowType)gbm_surf, NULL);
    if (egl_surface == EGL_NO_SURFACE) {
        fprintf(stderr, "eglCreateWindowSurface failed\n");
        return -1;
    }
    
    if (!eglMakeCurrent(egl_display, egl_surface, egl_surface, egl_context)) {
        fprintf(stderr, "eglMakeCurrent failed\n");
        return -1;
    }
    
    printf("GL vendor: %s\n", glGetString(GL_VENDOR));
    printf("GL renderer: %s\n", glGetString(GL_RENDERER));
    printf("GL version: %s\n", glGetString(GL_VERSION));
    
    return 0;
}

/* Framebuffer callbacks */
static void drm_fb_destroy(struct gbm_bo *bo, void *data) {
    struct drm_fb *fb = data;
    if (fb->fb_id)
        drmModeRmFB(drm_fd, fb->fb_id);
    free(fb);
}

static struct drm_fb *drm_fb_get(struct gbm_bo *bo) {
    struct drm_fb *fb = gbm_bo_get_user_data(bo);
    if (fb) return fb;
    
    fb = calloc(1, sizeof(*fb));
    fb->bo = bo;
    
    uint32_t width = gbm_bo_get_width(bo);
    uint32_t height = gbm_bo_get_height(bo);
    uint32_t stride = gbm_bo_get_stride(bo);
    uint32_t handle = gbm_bo_get_handle(bo).u32;
    
    int ret = drmModeAddFB(drm_fd, width, height, 24, 32, stride, handle, &fb->fb_id);
    if (ret) {
        fprintf(stderr, "drmModeAddFB failed: %s\n", strerror(errno));
        free(fb);
        return NULL;
    }
    
    gbm_bo_set_user_data(bo, fb, drm_fb_destroy);
    return fb;
}

/* Page flip handler */
static void page_flip_handler(int fd, unsigned int frame,
                               unsigned int sec, unsigned int usec,
                               void *data) {
    int *waiting = data;
    *waiting = 0;
}

/* Main render loop */
static void render_loop(GLuint program) {
    /* Triangle vertices: position (x,y) and color (r,g,b) */
    static const GLfloat vertices[] = {
        /* Position      Color */
         0.0f,  0.8f,   1.0f, 0.0f, 0.0f,  /* Top - Red */
        -0.8f, -0.8f,   0.0f, 1.0f, 0.0f,  /* Bottom left - Green */
         0.8f, -0.8f,   0.0f, 0.0f, 1.0f,  /* Bottom right - Blue */
    };
    
    GLint pos_loc = glGetAttribLocation(program, "pos");
    GLint color_loc = glGetAttribLocation(program, "color");
    
    glEnableVertexAttribArray(pos_loc);
    glEnableVertexAttribArray(color_loc);
    
    glVertexAttribPointer(pos_loc, 2, GL_FLOAT, GL_FALSE, 
                          5 * sizeof(GLfloat), vertices);
    glVertexAttribPointer(color_loc, 3, GL_FLOAT, GL_FALSE,
                          5 * sizeof(GLfloat), vertices + 2);
    
    glViewport(0, 0, drm_mode.hdisplay, drm_mode.vdisplay);
    
    struct gbm_bo *bo = NULL;
    struct gbm_bo *prev_bo = NULL;
    
    drmEventContext ev = {
        .version = DRM_EVENT_CONTEXT_VERSION,
        .page_flip_handler = page_flip_handler,
    };
    
    float rotation = 0.0f;
    int waiting_for_flip = 0;
    
    printf("Starting render loop...\n");
    
    while (1) {
        /* Clear and draw */
        glClearColor(0.1f, 0.1f, 0.15f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        
        /* Simple color animation */
        float r = 0.5f + 0.5f * sinf(rotation);
        float g = 0.5f + 0.5f * sinf(rotation + 2.0f);
        float b = 0.5f + 0.5f * sinf(rotation + 4.0f);
        glClearColor(r * 0.2f, g * 0.2f, b * 0.2f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        
        glDrawArrays(GL_TRIANGLES, 0, 3);
        
        rotation += 0.02f;
        
        /* Swap buffers */
        eglSwapBuffers(egl_display, egl_surface);
        
        /* Get front buffer for scanout */
        bo = gbm_surface_lock_front_buffer(gbm_surf);
        struct drm_fb *fb = drm_fb_get(bo);
        
        if (!fb) {
            fprintf(stderr, "Failed to get framebuffer\n");
            break;
        }
        
        /* First frame: set mode */
        if (!prev_bo) {
            int ret = drmModeSetCrtc(drm_fd, crtc_id, fb->fb_id, 0, 0,
                                      &connector_id, 1, &drm_mode);
            if (ret) {
                fprintf(stderr, "drmModeSetCrtc failed: %s\n", strerror(errno));
            }
        } else {
            /* Page flip for subsequent frames */
            waiting_for_flip = 1;
            int ret = drmModePageFlip(drm_fd, crtc_id, fb->fb_id,
                                       DRM_MODE_PAGE_FLIP_EVENT, &waiting_for_flip);
            if (ret) {
                fprintf(stderr, "drmModePageFlip failed: %s\n", strerror(errno));
                waiting_for_flip = 0;
            }
            
            while (waiting_for_flip) {
                fd_set fds;
                FD_ZERO(&fds);
                FD_SET(drm_fd, &fds);
                select(drm_fd + 1, &fds, NULL, NULL, NULL);
                drmHandleEvent(drm_fd, &ev);
            }
            
            gbm_surface_release_buffer(gbm_surf, prev_bo);
        }
        
        prev_bo = bo;
    }
}

/* Simple sin function for animation */
static float sinf(float x) {
    /* Taylor series approximation */
    float x2 = x * x;
    float x3 = x2 * x;
    float x5 = x3 * x2;
    float x7 = x5 * x2;
    return x - x3/6.0f + x5/120.0f - x7/5040.0f;
}

int main(int argc, char *argv[]) {
    printf("\n");
    printf("==========================================\n");
    printf("  RG353V OpenGL ES 2.0 Triangle Demo\n");
    printf("  Direct DRM/KMS rendering\n");
    printf("==========================================\n");
    printf("\n");
    
    /* Mount filesystems if running as init */
    if (getpid() == 1) {
        printf("Running as PID 1, mounting filesystems...\n");
        mount_filesystems();
    }
    
    /* Initialize graphics stack */
    printf("Initializing DRM...\n");
    if (init_drm() < 0) {
        fprintf(stderr, "Failed to initialize DRM\n");
        return 1;
    }
    
    printf("Initializing GBM...\n");
    if (init_gbm() < 0) {
        fprintf(stderr, "Failed to initialize GBM\n");
        return 1;
    }
    
    printf("Initializing EGL...\n");
    if (init_egl() < 0) {
        fprintf(stderr, "Failed to initialize EGL\n");
        return 1;
    }
    
    printf("Creating shader program...\n");
    GLuint program = create_program();
    if (!program) {
        fprintf(stderr, "Failed to create shader program\n");
        return 1;
    }
    
    glUseProgram(program);
    
    /* Enter render loop - never returns */
    render_loop(program);
    
    return 0;
}
