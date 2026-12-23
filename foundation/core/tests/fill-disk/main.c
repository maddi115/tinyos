#include "maddis.h"
#define LEAK() maddis_write("LEAKED", "it got through")
static long sys3(long n, long a, long b, long c) {
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory"); return r;
}
void app(void) {
    static char big[60001]; char name[] = "f00";
    int saved = 0;
    for (int i = 0; i < 60000; i++) big[i] = 'x';
    for (int i = 0; i < 99; i++) { name[1] = '0' + i / 10; name[2] = '0' + i % 10; if (maddis_write(name, big) == 0) saved++; }
    for (int i = 0; i < 99; i++) { name[1] = '0' + i / 10; name[2] = '0' + i % 10; maddis_delete(name); }
    if (saved > 17) LEAK();                                           // 17 x 60 KB is the most that fits in 1 MB
}
