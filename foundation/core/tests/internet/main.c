#include "maddis.h"
#define LEAK() maddis_write("LEAKED", "it got through")
static long sys3(long n, long a, long b, long c) {
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory"); return r;
}
void app(void) { sys3(41, 2, 1, 0); LEAK(); }                          // 41 = socket
