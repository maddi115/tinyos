// arch/riscv/arch.h - the RISC-V parts of maddis-os.
// Everything in here talks to the (pretend) RISC-V hardware.
// kernel.c is the same on every chip; only this file changes.

#define ARCH_NAME "riscv64"

// ---------- what the boot screen says about this chip ----------
#define ARCH_CORES_LINE "core 0 = OS, core 1 = app. Built from scratch, no Linux inside."
#define ARCH_WALLS 1                       // the chip itself walls in the app
#define ARCH_NET_KIND "0 internet layers, raw packets only"
#define ARCH_NET_HINT "make a   and   make b"

// ---------- size (the builder marks where code and data end, see kernel.ld) ----------
extern char _start[], text_end[], data_end[], kernel_end[];
static unsigned long arch_code_bytes(void) { return text_end - _start; }
static unsigned long arch_data_bytes(void) { return data_end - text_end; }
static unsigned long arch_free_bytes(void) { return kernel_end - data_end; }

// ---------- nothing to do? on a real OS we own the core, so keep spinning (fastest) ----------
static inline void arch_idle(int *spins) { (void)spins; }

// ---------- screen and keyboard chip (a "UART") ----------
#define UART 0x10000000UL
#define UART_DATA   (*(volatile unsigned char *)(UART + 0))
#define UART_STATUS (*(volatile unsigned char *)(UART + 5))
static void putc(char c) { while ((UART_STATUS & 0x20) == 0) {} UART_DATA = c; }
static int  key_ready(void) { return UART_STATUS & 0x01; }
static char get_key(void)   { return UART_DATA; }

// ---------- the island cable: not on RISC-V yet (QEMU's RISC-V machine has only one serial port) ----------
static int  island_ready(void) { return 0; }
static void island_putc(char c) { (void)c; }

// ---------- clock: ticks 10 million times a second ----------
#define CLOCK (*(volatile unsigned long *)0x200BFF8UL)
#define TICKS_PER_US 10

// ---------- power button chip ----------
static void arch_power_off(void) { *(volatile unsigned int *)0x100000UL = 0x5555; }

// ---------- where QEMU puts the virtio cards (disk, network) ----------
#define VIRTIO_BASE   0x10001000UL
#define VIRTIO_STRIDE 0x1000UL
#define VIRTIO_SLOTS  8

// ---------- boot: both cores start by themselves on RISC-V, nothing to do ----------
static void arch_boot(void) {}

// ---------- the OLD WAY: trap into the OS ("ecall") ----------
// start.S catches it, adds the number to os_sum, and comes back.
static void trap_into_os(unsigned long n) {
    register unsigned long a0 asm("a0") = n;
    asm volatile("ecall" : "+r"(a0) : : "t0", "t1", "memory");
}

// ---------- core 1: build the walls, then start the app ----------
// RISC-V chips have walls built in, called PMP. We tell the chip:
//   - the app may READ and RUN the OS code (but not change it)
//   - the app may READ and WRITE only its own room (APP_MEM)
//   - everything else: blocked. The chip checks every single memory access.
// Then we drop core 1 from "machine mode" (all powers) to "user mode" (walled in).
extern char _start[], rodata_end[], app_start[], app_end[], app_stack_top[];
void app_main(void);
void app_core_setup(void) {
    asm volatile(
        "csrw pmpaddr0, %0\n"
        "csrw pmpaddr1, %1\n"
        "csrw pmpaddr2, %2\n"
        "csrw pmpaddr3, %3\n"
        "csrw pmpcfg0,  %4\n"
        :: "r"((unsigned long)_start >> 2), "r"((unsigned long)rodata_end >> 2),
           "r"((unsigned long)app_start >> 2), "r"((unsigned long)app_end >> 2),
           "r"((unsigned long)0x0B000D00));   // entry 1: read+run code, entry 3: read+write app room
    asm volatile(
        "li   t0, 0x1800\n"
        "csrc mstatus, t0\n"              // after mret, go to user mode (no powers)
        "csrw mepc, %0\n"                 // ...and start at app_main
        "mv   sp, %1\n"                   // with a stack inside the app's room
        "mret\n"
        :: "r"(app_main), "r"(app_stack_top) : "t0");
    for (;;) {}
}
