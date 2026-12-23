// arch/x86/arch.h - the x86_64 parts of maddis-os.
// Everything in here talks to the (pretend or real) x86 hardware.
// kernel.c is the same on every chip; only this file changes.
//
// The pretend computer is QEMU's "microvm": a tiny x86 machine with
// the same virtio cards as the RISC-V one, so the disk and network code is shared.

#define ARCH_NAME "x86_64"

// ---------- talking to chips through "ports" (an x86 thing) ----------
static inline void outb(u16 port, u8 v) { asm volatile("outb %0, %1" :: "a"(v), "Nd"(port)); }
static inline u8   inb(u16 port) { u8 v; asm volatile("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }

// ---------- what the boot screen says about this chip ----------
#define ARCH_CORES_LINE "core 0 = OS, core 1 = app. Built from scratch, no Linux inside."
#define ARCH_WALLS 1                       // the chip itself walls in the app
#define ARCH_NET_KIND "0 internet layers, raw packets only"
#define ARCH_NET_HINT "make a-x86   and   make b-x86"

// ---------- size (the builder marks where code and data end, see kernel.ld) ----------
extern char _start[], text_end[], data_end[], kernel_end[];
static unsigned long arch_code_bytes(void) { return text_end - _start; }
static unsigned long arch_data_bytes(void) { return data_end - text_end; }
static unsigned long arch_free_bytes(void) { return kernel_end - data_end; }

// ---------- nothing to do? on a real OS we own the core, so keep spinning (fastest) ----------
static inline void arch_idle(int *spins) { (void)spins; asm volatile("pause"); }

// ---------- screen and keyboard chip (serial port COM1) ----------
#define COM1 0x3F8
static void putc(char c) { while ((inb(COM1 + 5) & 0x20) == 0) {} outb(COM1, c); }
static int  key_ready(void) { return inb(COM1 + 5) & 0x01; }
static char get_key(void)   { return inb(COM1); }

// ---------- the island cable: a second serial port (COM2) ----------
// QEMU offers COM2 on localhost:4444, and island.exe on Windows connects to it.
// If nothing is plugged in, the chip reads back 0xFF and we skip it.
#define COM2 0x2F8
static int  island_ready(void) { return inb(COM2 + 5) != 0xFF; }
static void island_putc(char c) { while ((inb(COM2 + 5) & 0x20) == 0) {} outb(COM2, c); }

// ---------- clock: the chip's own tick counter (TSC) ----------
// It ticks about as fast as the CPU (billions per second), so at boot
// we measure how many ticks happen in one microsecond.
static inline u64 rdtsc(void) { u32 lo, hi; asm volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((u64)hi << 32) | lo; }
#define CLOCK rdtsc()
static u64 tsc_per_us = 1000;
#define TICKS_PER_US tsc_per_us

// ---------- power off ----------
// QEMU's "debug exit" port: writing to it turns the pretend computer off.
static void arch_power_off(void) { outb(0xF4, 0); }

// ---------- where QEMU microvm puts the virtio cards (disk, network) ----------
#define VIRTIO_BASE   0xFEB00000UL
#define VIRTIO_STRIDE 0x200UL
#define VIRTIO_SLOTS  8

// ---------- the OLD WAY: trap into the OS ("int 0x80") ----------
// start.S catches it, adds the number to os_sum, and comes back.
static void trap_into_os(unsigned long n) {
    asm volatile("int $0x80" :: "a"(n) : "memory");
}

// =====================================================================
// BOOT. On x86 only core 0 starts by itself. Core 0 sets up the
// tables the chip needs, then wakes up core 1.
// =====================================================================
extern char _start[], rodata_end[], app_start[], app_end[], app_stack_top[], stack_top[];
extern u64 gdt[], pml4[], pt0[];
extern char tramp_start[], tramp_end[];
extern char trap_entry[], wall_pf[], wall_err[], wall_noerr[];
void app_main(void);

// The "TSS": tells the chip which stack to use when the app traps into the OS.
static struct __attribute__((packed)) {
    u32 r0; u64 rsp0, rsp1, rsp2, r1, ist[7], r2; u16 r3, iomap;
} tss;

// The "IDT": where to jump for each kind of trap.
static struct __attribute__((packed)) {
    u16 off_lo, sel; u8 ist, type; u16 off_mid; u32 off_hi, zero;
} idt[256] __attribute__((aligned(16)));
static struct __attribute__((packed)) { u16 limit; u64 base; } idtr;

static void set_gate(int n, void *fn, u8 type) {
    u64 a = (u64)fn;
    idt[n].off_lo = a; idt[n].sel = 0x08; idt[n].ist = 0; idt[n].type = type;
    idt[n].off_mid = a >> 16; idt[n].off_hi = a >> 32; idt[n].zero = 0;
}

// The old PIT timer chip ticks 1,193,182 times a second. We use it once,
// to measure how fast the TSC ticks.
static u16 pit_read(void) { outb(0x43, 0x00); u8 lo = inb(0x40); u8 hi = inb(0x40); return lo | (hi << 8); }
static void measure_clock(void) {
    outb(0x43, 0x34); outb(0x40, 0); outb(0x40, 0);     // timer 0 counts down from 65536, forever
    u16 prev = pit_read();
    u64 ticks = 0, tries = 0, t0 = rdtsc();
    while (ticks < 11932 && tries++ < 50000000) {      // 11932 PIT ticks = 10 milliseconds
        u16 now = pit_read();
        ticks += (u16)(prev - now);
        prev = now;
    }
    u64 t1 = rdtsc();
    if (ticks >= 11932) tsc_per_us = (t1 - t0) / 10000;
    if (tsc_per_us == 0) tsc_per_us = 1;
}
static void wait_us(u64 us) { u64 end = rdtsc() + us * tsc_per_us; while (rdtsc() < end) {} }

// The local APIC: each core's own "doorbell" chip. Core 0 uses it to wake core 1.
#define LAPIC(reg) (*(volatile u32 *)(0xFEE00000UL + (reg)))
static void lapic_send(u32 cmd) {
    LAPIC(0x310) = 0;
    LAPIC(0x300) = cmd;
    while (LAPIC(0x300) & (1 << 12)) {}                 // wait until it's delivered
}

static void arch_boot(void) {
    // 1) the walls: mark which 4 KB pages the app may touch.
    //    page table bits: 1 = present, 2 = writable, 4 = the app (user mode) may use it
    for (u64 a = (u64)_start; a < (u64)rodata_end; a += 4096) pt0[a >> 12] = a | 1 | 4;      // code: read + run
    for (u64 a = (u64)app_start; a < (u64)app_end; a += 4096) pt0[a >> 12] = a | 1 | 2 | 4;  // app room: read + write
    asm volatile("mov %%cr3, %%rax; mov %%rax, %%cr3" ::: "rax", "memory");               // chip: re-read the tables

    // 2) the TSS: core 1 uses its own OS stack when the app traps
    tss.rsp0 = (u64)stack_top - 4096;
    tss.iomap = sizeof tss;
    u64 base = (u64)&tss, limit = sizeof tss - 1;
    gdt[5] = (limit & 0xFFFF) | ((base & 0xFFFFFF) << 16) | (0x89UL << 40) | ((base >> 24 & 0xFF) << 56);
    gdt[6] = base >> 32;

    // 3) the IDT: every trap from the app is a wall hit, except int 0x80 (the old way)
    static const u8 has_code[32] = { [8]=1, [10]=1, [11]=1, [12]=1, [13]=1, [14]=1, [17]=1, [21]=1, [29]=1, [30]=1 };
    for (int i = 0; i < 32; i++) set_gate(i, has_code[i] ? wall_err : wall_noerr, 0x8E);
    set_gate(14, wall_pf, 0x8E);                        // page fault = touched memory outside its room
    set_gate(0x80, trap_entry, 0xEE);                   // the app is allowed to call this one
    idtr.limit = sizeof idt - 1; idtr.base = (u64)idt;
    asm volatile("lidt %0" :: "m"(idtr));

    // 4) measure the clock, then wake core 1
    measure_clock();
    for (long i = 0; i < tramp_end - tramp_start; i++)  // core 1 wakes up at 0x8000
        ((volatile char *)0x8000)[i] = tramp_start[i];
    LAPIC(0xF0) = 0x1FF;                                // turn on our doorbell chip
    lapic_send(0x000C4500);                             // INIT: "core 1, get ready"
    wait_us(10000);
    lapic_send(0x000C4608);                             // START: "begin at 0x8000"
    wait_us(200);
    lapic_send(0x000C4608);                             // (twice, the official recipe)
}

// ---------- core 1: build the walls, then start the app ----------
// x86 has walls built in too: "page tables" + "rings".
// Ring 0 = the OS (all powers). Ring 3 = the app (walled in).
// The page tables (set up above) say which pages ring 3 may touch.
void app_core_setup(void) {
    asm volatile("lidt %0" :: "m"(idtr));
    asm volatile("ltr %w0" :: "r"(0x28));               // load the TSS
    asm volatile(
        "pushq %0\n"                                    // the app's stack segment (ring 3)
        "pushq %1\n"                                    // the app's stack, inside its room
        "pushq $2\n"                                    // flags: interrupts off
        "pushq %2\n"                                    // the app's code segment (ring 3)
        "pushq %3\n"                                    // ...and start at app_main
        "iretq\n"                                       // drop to ring 3 (no powers)
        :: "r"((u64)0x1B), "r"(app_stack_top), "r"((u64)0x23), "r"(app_main));
    for (;;) {}
}
