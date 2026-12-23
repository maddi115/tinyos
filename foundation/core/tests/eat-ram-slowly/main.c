#include "maddis.h"
// 9 = mmap, 0x21 = shared + blank. the lock lets this through (it looks like the mailbox), so the 64 MB limit has to hold
static long more(void) {
    long r; register long d __asm__("r10") = 0x21, e __asm__("r8") = 3, f __asm__("r9") = 0;
    __asm__ volatile("syscall" : "=a"(r) : "a"(9l), "D"(0l), "S"(8l << 20), "d"(3l), "r"(d), "r"(e), "r"(f) : "rcx", "r11", "memory");
    return r;
}
void app(void) {
    int got = 0;
    for (int i = 0; i < 60; i++) { long p = more(); if (p > 0) { got++; for (int k = 0; k < 8 << 20; k += 4096) ((volatile char *)p)[k] = 1; } }
    if (got > 8) maddis_write("LEAKED", "it got through");
}
