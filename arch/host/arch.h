// arch/host/arch.h - maddis-os as a normal program ("hosted mode").
//
// Same kernel.c, but instead of talking to chips it borrows a few simple things
// from whatever OS you're on (Windows, Linux or Mac). Everything borrowed is in
// one file, arch/host/host.c, so you can read exactly what we take and nothing more.
//
//   core 0 (the OS)  = the main thread       core 1 (the app) = a second thread
//   screen/keyboard  = your terminal         disk             = a file, disk.img
//   network          = UDP (reaches other PCs, even over the internet)
//   island cable     = a local connection on port 4444 (island.exe connects to it)
//   walls            = none yet (the chip can't help us here; the real OS has them)

#if defined(_WIN32)
#define ARCH_NAME       "hosted on Windows"
#elif defined(__APPLE__)
#define ARCH_NAME       "hosted on Mac"
#else
#define ARCH_NAME       "hosted on Linux"
#endif
#define ARCH_CORES_LINE "OS + app on 2 threads, running on your real cores. Hosted mode."
#define ARCH_WALLS      0
#define ARCH_NET_HINT   "maddis a   and   maddis b"
#define ARCH_NET_KIND   "your own MDOS packets, inside UDP envelopes"
#define APP_MEM                            // no walls, so the app has no special room
#define ARCH_HOSTED

// ---------- borrowed from host.c ----------
void     host_putc(char c);
int      host_key_ready(void);
char     host_get_key(void);
u64      host_clock_ns(void);
void     host_exit(void);
void     host_start_app(void (*fn)(void));
void     host_trap(void);
void     host_rest(int ms);
int      host_disk_open(void);
int      host_disk_rw(void *buf, u32 bytes, int write);
int      host_net_init(void);
void     host_net_send(const u8 *frame, u32 len);
u32      host_net_receive(u8 *out, u32 max);
int      host_island_ready(void);
void     host_island_putc(char c);
unsigned long host_program_bytes(void);

// ---------- screen and keyboard = your terminal ----------
static void putc(char c)    { host_putc(c); }
static int  key_ready(void) { return host_key_ready(); }
static char get_key(void)   { return host_get_key(); }

// ---------- clock: nanoseconds ----------
#define CLOCK host_clock_ns()
#define TICKS_PER_US 1000

static void arch_power_off(void) { host_exit(); }

// ---------- disk = a normal file ----------
#define ARCH_DISK
static int arch_disk_open(void) { return host_disk_open(); }
static int arch_disk_rw(void *buf, u32 bytes, int write) { return host_disk_rw(buf, bytes, write); }

// ---------- network = UDP ----------
#define ARCH_NET
static int  arch_net_init(void) { return host_net_init(); }
static void arch_net_send(const u8 *frame, u32 len) { host_net_send(frame, len); }
static u32  arch_net_receive(u8 *out, u32 max) { return host_net_receive(out, max); }

// ---------- the island cable ----------
static int  island_ready(void) { return host_island_ready(); }
static void island_putc(char c) { host_island_putc(c); }

// ---------- size: the whole program file ----------
static unsigned long arch_code_bytes(void) { return host_program_bytes(); }
static unsigned long arch_data_bytes(void) { return 0; }
static unsigned long arch_free_bytes(void) { return 0; }

// ---------- boot: start the app on its own thread ----------
void app_main(void);
static void arch_boot(void) { host_start_app(app_main); }

// ---------- the OLD WAY: the app traps into the OS ----------
// Here "the OS" is Windows/Linux/Mac: each number costs one real trip into it.
// That's exactly what normal programs pay, so speedtest compares your mailbox to that.
extern u64 os_sum;
static void trap_into_os(u64 n) {
    host_trap();                                       // one real trip into Windows/Linux/Mac
    __atomic_fetch_add(&os_sum, n, __ATOMIC_RELAXED);
}

// ---------- nothing to do? spin a little (fast), then rest (saves battery) ----------
static void arch_idle(int *spins) {
    if (*spins < 1000000) ++*spins;
    if (*spins < 20000) return;                        // stay fast while things are happening
    host_rest(*spins < 20200 ? 1 : 10);                // quiet: nap 1 ms, then 10 ms once it's been quiet a while
}
