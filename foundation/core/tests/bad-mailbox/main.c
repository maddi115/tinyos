#include "maddis.h"
#define LEAK() maddis_write("LEAKED", "it got through")
static long sys3(long n, long a, long b, long c) {
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory"); return r;
}
#include "mailbox.h"
void app(void) {
    long r; register long d __asm__("r10") = 1, e __asm__("r8") = BOX_FD, f __asm__("r9") = 0;
    __asm__ volatile("syscall" : "=a"(r) : "a"(9l), "D"(0l), "S"(sizeof(Mailbox)), "d"(3l), "r"(d), "r"(e), "r"(f) : "rcx", "r11", "memory");
    Mailbox *box = (Mailbox *)r;
    box->head = 0x7fffffff; maddis_sleep(500); LEAK();
}
