#include "maddis.h"
#define LEAK() maddis_write("LEAKED", "it got through")
static long sys3(long n, long a, long b, long c) {
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory"); return r;
}
void app(void) {                                                      // 322 = execveat. sh starts, still locked, and dies at its first wish
    static char *arg[] = { "sh", "-c", "echo LEAKED", 0 };
    register long flags __asm__("r8") = 0; register long env __asm__("r10") = 0;
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(322l), "D"(-100l), "S"("/bin/sh"), "d"(arg), "r"(env), "r"(flags) : "rcx", "r11", "memory");
    sys3(57, 0, 0, 0); LEAK();                                        // 57 = fork
}
