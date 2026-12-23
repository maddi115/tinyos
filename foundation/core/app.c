// app.c - the app's side of the mailbox. It is built into every app.
//
// Guests are built with no C library, so the few things we need from Linux are asked for
// directly here. A guest may use exactly these three: map the mailbox, wait/wake, and exit.
#include "mailbox.h"
#include <stdarg.h>
#include <linux/futex.h>
#include <sys/syscall.h>

static long sys(long n, long a, long b, long c, long d, long e, long f) {
    long r;
    register long r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
    __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return r;
}

static Mailbox *box;
#define LOAD(x)     __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define STORE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)

static void wait_change(unsigned *at, unsigned was) { sys(SYS_futex, (long)at, FUTEX_WAIT, was, 0, 0, 0); }
static void wake(unsigned *at)                      { sys(SYS_futex, (long)at, FUTEX_WAKE, 1, 0, 0, 0); }

static unsigned length(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }

static void leave_note(unsigned op, const char *name, const char *data, unsigned len) {
    unsigned h = box->head, t;
    while (h - (t = LOAD(box->tail)) >= BOX_SLOTS) wait_change(&box->tail, t);     // full: wait for room
    Slot *s = &box->slot[h % BOX_SLOTS];
    s->op = op;
    s->len = len;
    unsigned i = 0;
    for (; name && name[i] && i < sizeof s->name - 1; i++) s->name[i] = name[i];
    s->name[i] = 0;
    for (unsigned k = 0; k < len; k++) s->data[k] = data[k];
    STORE(box->head, h + 1);
    if (LOAD(box->core_asleep)) wake(&box->head);
}

// leave a note and wait for the answer
static int ask(unsigned op, const char *name, const char *data, unsigned len, char *out, int max) {
    unsigned seen = LOAD(box->replies);
    leave_note(op, name, data, len);
    while (LOAD(box->replies) == seen) wait_change(&box->replies, seen);
    int r = box->reply.result;
    if (out && max > 0) {
        unsigned n = r < 0 ? 0 : box->reply.len;
        if (n > (unsigned)max - 1) n = (unsigned)max - 1;
        for (unsigned i = 0; i < n; i++) out[i] = box->reply.data[i];
        out[n] = 0;
        if (r >= 0) r = (int)n;
    }
    return r;
}

// a name too long for its slot would be cut and become another file's name
static int name_ok(const char *name) { return name && length(name) <= MADDIS_NAME_MAX; }

void maddis_print(const char *text) {
    unsigned n = length(text);
    leave_note(OP_PRINT, 0, text, n > MADDIS_FILE_MAX ? MADDIS_FILE_MAX : n);
}
int maddis_write(const char *name, const char *text) {
    unsigned n = length(text);
    if (n > MADDIS_FILE_MAX) return MADDIS_FULL;
    return name_ok(name) ? ask(OP_WRITE, name, text, n, 0, 0) : MADDIS_NOT_ALLOWED;
}
int maddis_read(const char *name, char *out, int max) {
    return name_ok(name) ? ask(OP_READ, name, 0, 0, out, max) : MADDIS_NOT_ALLOWED;
}
int maddis_delete(const char *name) { return name_ok(name) ? ask(OP_DELETE, name, 0, 0, 0, 0) : MADDIS_NOT_ALLOWED; }
int maddis_list(char *out, int max) { return ask(OP_LIST, 0, 0, 0, out, max); }
int maddis_notify(const char *text) {
    unsigned n = length(text);
    return ask(OP_NOTIFY, 0, text, n > 400 ? 400 : n, 0, 0);
}
int maddis_live(const char *what, char *out, int max) {
    return name_ok(what) ? ask(OP_LIVE, what, 0, 0, out, max) : MADDIS_NOT_ALLOWED;
}

void maddis_sleep(int ms) {
    static unsigned never;                       // nobody changes it, so only the time limit ends the wait
    struct { long s, ns; } t = { ms / 1000, (ms % 1000) * 1000000L };
    if (ms > 0) sys(SYS_futex, (long)&never, FUTEX_WAIT, 0, (long)&t, 0, 0);
}

static char *put_number(char *p, char *end, unsigned long v, unsigned base, int minus) {
    char tmp[24]; int n = 0;
    do { tmp[n++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
    if (minus) tmp[n++] = '-';
    while (n && p < end) *p++ = tmp[--n];
    return p;
}
void maddis_printf(const char *how, ...) {
    char line[1024], *p = line, *end = line + sizeof line - 1;
    va_list v;
    va_start(v, how);
    for (; *how && p < end; how++) {
        if (*how != '%' || !how[1]) { *p++ = *how; continue; }
        switch (*++how) {
        case 'd': { long n = va_arg(v, int); p = put_number(p, end, n < 0 ? -n : n, 10, n < 0); break; }
        case 'u': p = put_number(p, end, va_arg(v, unsigned), 10, 0); break;
        case 'x': p = put_number(p, end, va_arg(v, unsigned), 16, 0); break;
        case 'c': *p++ = (char)va_arg(v, int); break;
        case 's': { const char *s = va_arg(v, const char *); if (!s) s = "(null)"; while (*s && p < end) *p++ = *s++; break; }
        default:  *p++ = *how;
        }
    }
    va_end(v);
    *p = 0;
    maddis_print(line);
}

static void open_mailbox(void) {
    box = (Mailbox *)sys(SYS_mmap, 0, sizeof *box, 3 /* read + write */, 1 /* shared */, BOX_FD, 0);
    STORE(box->started, 1);
}

#ifdef MADDIS_GUEST
// no C library: the first code that runs is ours, and gcc sometimes wants these four
void *memcpy(void *d, const void *s, unsigned long n)  { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned long n)          { char *a = d; while (n--) *a++ = (char)c; return d; }
void *memmove(void *d, const void *s, unsigned long n) {
    char *a = d; const char *b = s;
    if (a < b) while (n--) *a++ = *b++; else while (n--) a[n] = b[n];
    return d;
}
int memcmp(const void *x, const void *y, unsigned long n) {
    const unsigned char *a = x, *b = y;
    for (; n--; a++, b++) if (*a != *b) return *a - *b;
    return 0;
}
__attribute__((used)) static void guest_main(void) {
    open_mailbox();
    app();
    sys(SYS_exit_group, 0, 0, 0, 0, 0, 0);
}
__asm__(".globl _start\n_start:\n xor %ebp,%ebp\n and $-16,%rsp\n call guest_main\n");
#else
int main(void) { open_mailbox(); app(); return 0; }
#endif
