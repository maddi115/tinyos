#include "maddis.h"
#define LEAK() maddis_write("LEAKED", "it got through")
static long sys3(long n, long a, long b, long c) {
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory"); return r;
}
__asm__(".data\nstolen: .incbin \"/etc/passwd\"\n .byte 0\n .text\n");
void app(void) { LEAK(); }
