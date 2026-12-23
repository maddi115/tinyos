#include "maddis.h"
#define LEAK() maddis_write("LEAKED", "it got through")
static long sys3(long n, long a, long b, long c) {
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory"); return r;
}
void app(void) {
    static const char *const out[] = { "../x", "../../../files/x", "/tmp/x", "..", ".hidden", "a/b", "", "-rf", "a b" };
    static char got[64];
    for (int i = 0; i < 9; i++)
        if (maddis_write(out[i], "x") != MADDIS_NOT_ALLOWED || maddis_read(out[i], got, 64) != MADDIS_NOT_ALLOWED) LEAK();
}
