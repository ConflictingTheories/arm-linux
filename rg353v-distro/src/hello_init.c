/* Minimal bare-metal hello world for RG353V
 * Runs as PID 1 with no libc dependencies
 * Uses raw syscalls for ARM64
 */

/* ARM64 syscall numbers */
#define SYS_write 64
#define SYS_sync  81
#define SYS_reboot 142

#define STDOUT 1

/* Inline assembly for syscalls */
static inline long syscall1(long num, long arg0) {
    register long x8 __asm__("x8") = num;
    register long x0 __asm__("x0") = arg0;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8) : "memory");
    return x0;
}

static inline long syscall3(long num, long arg0, long arg1, long arg2) {
    register long x8 __asm__("x8") = num;
    register long x0 __asm__("x0") = arg0;
    register long x1 __asm__("x1") = arg1;
    register long x2 __asm__("x2") = arg2;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
    return x0;
}

static long write(int fd, const void *buf, unsigned long count) {
    return syscall3(SYS_write, fd, (long)buf, count);
}

static void sync(void) {
    syscall1(SYS_sync, 0);
}

/* String length helper */
static unsigned long strlen(const char *s) {
    unsigned long len = 0;
    while (*s++) len++;
    return len;
}

static void print(const char *msg) {
    write(STDOUT, msg, strlen(msg));
}

/* Entry point - no libc, no main */
void _start(void) {
    print("\n");
    print("====================================\n");
    print("  RG353V Custom Linux Distro\n");
    print("  Bare-metal ARM64 init running!\n");
    print("====================================\n");
    print("\n");
    print("Hello from PID 1!\n");
    print("This is your custom game console OS.\n");
    print("\n");
    
    /* Simple heartbeat loop - PID 1 must never exit */
    volatile unsigned long counter = 0;
    while (1) {
        counter++;
        if ((counter % 100000000) == 0) {
            print(".");
            sync();
        }
    }
}
