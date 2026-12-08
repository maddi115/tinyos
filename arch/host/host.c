// arch/host/host.c - everything maddis-os borrows from Windows, Linux or Mac in hosted mode.
//
// This is the ONLY file that knows which OS it's on. kernel.c stays the same everywhere.
// Each section is short on purpose: borrow the smallest simple thing, no libraries.
//
//   maddis              -> start (files in disk.img)
//   maddis a            -> window A, chat with window B on this PC
//   maddis b            -> window B (files in disk-b.img)
//   maddis a 1.2.3.4    -> window A, chat with window B on another PC (UDP)

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <conio.h>
#include <mmsystem.h>                     // timeBeginPeriod
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned int  u32;
typedef unsigned long long u64;

void kmain(void);

static const char *disk_name = "disk.img";
static int mode = 0;                      // 0 = alone, 'a' or 'b' = chat window
static const char *peer = "127.0.0.1";    // where the other window is

// =============== SCREEN AND KEYBOARD: your terminal ===============
static char out[4096];
static int out_len = 0;
static void flush_out(void) { if (out_len) { fwrite(out, 1, out_len, stdout); fflush(stdout); out_len = 0; } }

void host_putc(char c) {
    out[out_len++] = c;
    if (c == '\n' || out_len == sizeof out) flush_out();
}

#ifdef _WIN32
static HANDLE in_handle;
static DWORD old_in_mode, old_out_mode;
static int piped = 0, piped_eof = 0;

static void terminal_raw(void) {
    in_handle = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE o = GetStdHandle(STD_OUTPUT_HANDLE);
    piped = !GetConsoleMode(in_handle, &old_in_mode);
    if (!piped) SetConsoleMode(in_handle, old_in_mode & ~(ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT));
    if (GetConsoleMode(o, &old_out_mode))                  // let colors (\033[...) work
        SetConsoleMode(o, old_out_mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}
static void terminal_restore(void) {
    flush_out();
    if (!piped) SetConsoleMode(in_handle, old_in_mode);
    SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), old_out_mode);
}
int host_key_ready(void) {
    flush_out();
    if (piped) { DWORD n = 0; if (!PeekNamedPipe(in_handle, NULL, 0, NULL, &n, NULL)) piped_eof = 1; return piped_eof || n > 0; }
    return _kbhit();
}
char host_get_key(void) {
    if (piped) {
        char c; DWORD got = 0;
        if (piped_eof || !ReadFile(in_handle, &c, 1, &got, NULL) || got == 0) { piped_eof = 1; return 3; }
        return c;
    }
    int c = _getch();
    if (c == 0 || c == 224) { _getch(); return 0; }       // arrow keys etc.: ignore
    return (char)c;
}
#else
static struct termios old_term;
static int is_tty = 0, input_eof = 0;

static void terminal_restore(void) {
    flush_out();
    if (is_tty) tcsetattr(0, TCSANOW, &old_term);
}
static void on_signal(int sig) { (void)sig; terminal_restore(); _exit(0); }
static void terminal_raw(void) {
    if (tcgetattr(0, &old_term) == 0) {
        is_tty = 1;
        struct termios t = old_term;
        t.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);   // every key comes straight to us, Ctrl+C too
        t.c_iflag &= ~(ICRNL | IXON);
        t.c_oflag &= ~OPOST;                             // we print \r\n ourselves
        tcsetattr(0, TCSANOW, &t);
    }
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal);
}
int host_key_ready(void) {
    flush_out();
    if (input_eof) return 1;
    struct pollfd p = { 0, POLLIN, 0 };
    return poll(&p, 1, 0) > 0;
}
char host_get_key(void) {
    char c;
    if (input_eof || read(0, &c, 1) != 1) { input_eof = 1; return 3; }   // input ended: like Ctrl+C
    return c;
}
#endif

void host_exit(void) { terminal_restore(); exit(0); }

// =============== CLOCK, THREADS, RESTING ===============
#ifdef _WIN32
u64 host_clock_ns(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (u64)((double)t.QuadPart * 1e9 / (double)f.QuadPart);
}
static DWORD WINAPI app_thread(LPVOID fn) { ((void (*)(void))fn)(); return 0; }
void host_start_app(void (*fn)(void)) { CreateThread(NULL, 0, app_thread, (LPVOID)fn, 0, NULL); }
void host_rest(int ms) { Sleep(ms); }

// one real trip into Windows: wait on an event that's always "on", so it returns right away
static HANDLE always_on;
void host_trap(void) { WaitForSingleObject(always_on, 0); }
#else
u64 host_clock_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec;
}
static void *app_thread(void *fn) { ((void (*)(void))fn)(); return NULL; }
void host_start_app(void (*fn)(void)) { pthread_t t; pthread_create(&t, NULL, app_thread, (void *)fn); }
void host_rest(int ms) { struct timespec t = { 0, ms * 1000000L }; nanosleep(&t, NULL); }

// one real trip into Linux/Mac: ask for our process number (the cheapest real request)
void host_trap(void) { (void)getppid(); }
#endif

// =============== DISK: one normal file ===============
static FILE *disk;
int host_disk_open(void) {
    disk = fopen(disk_name, "r+b");
    if (!disk) disk = fopen(disk_name, "w+b");          // first time: make it
    return disk != NULL;
}
int host_disk_rw(void *buf, u32 bytes, int write) {
    if (!disk || fseek(disk, 0, SEEK_SET) != 0) return 0;
    if (write) { int ok = fwrite(buf, 1, bytes, disk) == bytes; fflush(disk); return ok; }
    return fread(buf, 1, bytes, disk) == bytes;          // a new, empty file reads as "no files yet"
}

// =============== NETWORK: UDP (window A on port 4321, window B on 4322) ===============
#ifdef _WIN32
typedef SOCKET sock_t;
#define NO_SOCK INVALID_SOCKET
static void sock_nonblock(sock_t s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }
static void sock_close(sock_t s) { closesocket(s); }
#else
typedef int sock_t;
#define NO_SOCK (-1)
static void sock_nonblock(sock_t s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK); }
static void sock_close(sock_t s) { close(s); }
#endif

static sock_t udp = NO_SOCK;
static struct sockaddr_in other;

static struct sockaddr_in addr(const char *ip, int port) {
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = inet_addr(ip);
    return a;
}

int host_net_init(void) {
    if (!mode) return 0;
    int mine = mode == 'a' ? 4321 : 4322, theirs = mode == 'a' ? 4322 : 4321;
    udp = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp == NO_SOCK) return 0;
    struct sockaddr_in me = addr(strcmp(peer, "127.0.0.1") ? "0.0.0.0" : "127.0.0.1", mine);
    if (bind(udp, (struct sockaddr *)&me, sizeof me) != 0) { sock_close(udp); udp = NO_SOCK; return 0; }
    sock_nonblock(udp);
    other = addr(peer, theirs);
    return 1;
}
void host_net_send(const u8 *frame, u32 len) {
    if (udp != NO_SOCK) sendto(udp, (const char *)frame, len, 0, (struct sockaddr *)&other, sizeof other);
}
u32 host_net_receive(u8 *out, u32 max) {
    if (udp == NO_SOCK) return 0;
    int n = recv(udp, (char *)out, max, 0);
    return n > 0 ? (u32)n : 0;
}

// =============== THE ISLAND CABLE: island.exe connects to 127.0.0.1:4444 ===============
static sock_t island_server = NO_SOCK, island = NO_SOCK;

static void island_listen(void) {
    island_server = socket(AF_INET, SOCK_STREAM, 0);
    if (island_server == NO_SOCK) return;
    int on = 1;
#ifdef _WIN32
    // Windows: "this spot is mine only", so a second maddis can't share it and confuse the pill
    setsockopt(island_server, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&on, sizeof on);
#else
    setsockopt(island_server, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof on);
#endif
    struct sockaddr_in a = addr("127.0.0.1", 4444);
    if (bind(island_server, (struct sockaddr *)&a, sizeof a) != 0 || listen(island_server, 1) != 0) {
        sock_close(island_server); island_server = NO_SOCK; return;   // another maddis already has it
    }
    sock_nonblock(island_server);
}
int host_island_ready(void) {
    if (island == NO_SOCK && island_server != NO_SOCK) {
        island = accept(island_server, NULL, NULL);       // did the island connect? (never waits)
        if (island != NO_SOCK) sock_nonblock(island);
    }
    if (island != NO_SOCK) {                              // still there? (peek, never waits)
        char c;
        if (recv(island, &c, 1, MSG_PEEK) == 0) { sock_close(island); island = NO_SOCK; }   // the pill closed
    }
    return island != NO_SOCK;
}
void host_island_putc(char c) {
    if (island == NO_SOCK) return;
    if (send(island, &c, 1, 0) != 1) { sock_close(island); island = NO_SOCK; }   // island closed
}

// =============== SIZE: how big the maddis program file is ===============
unsigned long host_program_bytes(void) {
    char path[1024];
#ifdef _WIN32
    if (!GetModuleFileNameA(NULL, path, sizeof path)) return 0;
#elif defined(__APPLE__)
    uint32_t n = sizeof path;
    if (_NSGetExecutablePath(path, &n) != 0) return 0;
#else
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    if (n <= 0) return 0;
    path[n] = 0;
#endif
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    return size > 0 ? (unsigned long)size : 0;
}

// =============== START ===============
int main(int argc, char **argv) {
    if (argc > 1 && (argv[1][0] == 'a' || argv[1][0] == 'b') && argv[1][1] == 0) {
        mode = argv[1][0];
        if (mode == 'b') disk_name = "disk-b.img";
        if (argc > 2) peer = argv[2];
    } else if (argc > 1) {
        printf("usage: maddis           start maddis-os\n"
               "       maddis a         chat window A (start this first)\n"
               "       maddis b         chat window B\n"
               "       maddis a 1.2.3.4 chat with window B on another PC\n");
        return 1;
    }
#ifdef _WIN32
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    timeBeginPeriod(1);                                  // let Sleep(1) really be ~1 ms
    always_on = CreateEventA(NULL, TRUE, TRUE, NULL);
#else
    signal(SIGPIPE, SIG_IGN);                            // island closing must not kill us
#endif
    terminal_raw();
    island_listen();
    kmain();                                             // the OS takes over and never returns
    return 0;
}
