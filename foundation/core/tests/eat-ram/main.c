#include "maddis.h"
#define LEAK() maddis_write("LEAKED", "it got through")
static long sys3(long n, long a, long b, long c) {
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory"); return r;
}
static volatile char big[500 << 20];
void app(void) { for (long i = 0; i < (long)sizeof big; i += 4096) big[i] = 1; LEAK(); }
