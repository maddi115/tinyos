# arch/x86/start.S - first code that runs on x86. Core 0 = OS, core 1 = app.
#
# An x86 chip wakes up in an old mode (16 or 32 bits). Before we can run
# our 64-bit C code we have to:
#   1) build "page tables" (a map of memory: what is where, who may touch it)
#   2) switch the chip into 64-bit "long mode"
# That's what most of this file does. RISC-V doesn't need any of it.

# ---- the "PVH note": tells QEMU where our 32-bit start is ----
.section .note.pvh, "a"
.align 4
.long 4                       # name size ("Xen" + 0)
.long 8                       # data size
.long 18                      # type 18 = "32-bit start address"
.asciz "Xen"
.quad pvh_start

# =====================================================================
# CORE 0 starts here, in 32-bit mode, with paging off.
# =====================================================================
.section .text.boot, "ax"
.code32
.global pvh_start
pvh_start:
    cli
    mov   $stack_top, %esp

    # --- clear the top two tables ---
    mov   $pml4, %edi
    xor   %eax, %eax
    mov   $2048, %ecx          # pml4 + pdpt = 2 x 4096 bytes = 2048 x 4
    rep stosl

    # --- level 4 -> level 3 -> level 2 (4 x 1 GB = the first 4 GB of memory) ---
    movl  $(pdpt + 7), pml4    # 7 = present + writable + app may pass through
    mov   $pdpt, %edi
    mov   $(pd + 7), %eax
    mov   $4, %ecx
1:  mov   %eax, (%edi)
    movl  $0, 4(%edi)
    add   $4096, %eax
    add   $8, %edi
    loop  1b

    # --- level 2: 2048 big 2 MB pages, OS only (0x83 = present + writable + big page) ---
    mov   $pd, %edi
    mov   $0x83, %eax
    mov   $2048, %ecx
2:  mov   %eax, (%edi)
    movl  $0, 4(%edi)
    add   $0x200000, %eax
    add   $8, %edi
    loop  2b

    # --- the first 2 MB (where maddis-os lives) uses small 4 KB pages,
    #     so we can wall off the app's room page by page ---
    movl  $(pt0 + 7), pd
    mov   $pt0, %edi
    mov   $3, %eax             # 3 = present + writable, OS only (arch.h opens some to the app)
    mov   $512, %ecx
3:  mov   %eax, (%edi)
    movl  $0, 4(%edi)
    add   $4096, %eax
    add   $8, %edi
    loop  3b

    # --- switch on 64-bit mode ---
    mov   %cr4, %eax
    or    $0x20, %eax          # PAE: bigger page tables
    mov   %eax, %cr4
    mov   $pml4, %eax
    mov   %eax, %cr3           # here is the map
    mov   $0xC0000080, %ecx
    rdmsr
    or    $0x100, %eax         # LME: long mode, please
    wrmsr
    mov   %cr0, %eax
    or    $0x80000001, %eax    # paging on
    mov   %eax, %cr0
    lgdt  gdtr
    ljmp  $0x08, $long64       # jump into 64-bit code

.code64
long64:
    mov   $0x10, %ax
    mov   %ax, %ds
    mov   %ax, %es
    mov   %ax, %ss
    xor   %ax, %ax
    mov   %ax, %fs
    mov   %ax, %gs
    mov   $stack_top, %rsp
    call  kmain
park:
    hlt
    jmp   park

# =====================================================================
# CORE 1 wakes up here, copied to address 0x8000, in 16-bit mode.
# It jumps straight to 64-bit mode using the tables core 0 already built.
# =====================================================================
.code16
.global tramp_start, tramp_end
tramp_start:
    cli
    mov   %cs, %ax
    mov   %ax, %ds
    lgdtl (tramp_gdtr - tramp_start)
    mov   $0x20, %eax
    mov   %eax, %cr4           # PAE
    mov   $pml4, %eax
    mov   %eax, %cr3
    mov   $0xC0000080, %ecx
    rdmsr
    or    $0x100, %eax         # long mode
    wrmsr
    mov   $0x80000011, %eax    # protection + paging on
    mov   %eax, %cr0
    ljmpl $0x08, $ap_long64
.align 4
tramp_gdtr:
    .word gdt_end - gdt - 1
    .long gdt
tramp_end:

.code64
ap_long64:
    mov   $0x10, %ax
    mov   %ax, %ds
    mov   %ax, %es
    mov   %ax, %ss
    mov   $stack_top - 4096, %rsp   # core 1's own OS stack
    call  app_core_setup            # build the walls, then start the app in ring 3
    jmp   park

# =====================================================================
# TRAPS: every trap from the app on core 1 lands in one of these.
# =====================================================================

# THE OLD WAY: the app stopped and came into the OS. Do the OS job, go back.
.global trap_entry
trap_entry:
    add   %rax, os_sum(%rip)   # the OS job: add the app's number to a total
    iretq

# The app touched memory outside its room ("page fault").
.global wall_pf
wall_pf:
    pop   %rbx                 # error code: bit 1 = it was a write, bit 4 = it tried to run code
    mov   $5, %rax             # 5 = read  (same numbers as RISC-V, so kernel.c can share them)
    test  $2, %rbx
    jz    1f
    mov   $7, %rax             # 7 = write
1:  test  $16, %rbx
    jz    2f
    mov   $1, %rax             # 1 = run
2:  mov   %cr2, %rbx           # the address it tried to touch
    jmp   wall_hit

# Any other rule broken (for example an OS-only instruction).
.global wall_err, wall_noerr
wall_noerr:
    pushq $0                   # make it look the same as one with an error code
wall_err:
    add   $8, %rsp             # drop the error code
    mov   $2, %rax             # 2 = OS-only instruction / other rule
    mov   (%rsp), %rbx         # where it happened

wall_hit:
    mov   %rax, wall_cause(%rip)    # remember what it tried
    mov   %rbx, wall_addr(%rip)     # ...and where
    movl  $0, app_job(%rip)         # cancel its job
    lock incq wall_hits(%rip)       # tell the OS (core 0 is watching this number)
    movq  $app_main, 0(%rsp)        # restart the app fresh, still walled in:
    movq  $0x23, 8(%rsp)            #   ring 3 code
    movq  $2, 16(%rsp)              #   interrupts off
    movq  $app_stack_top, 24(%rsp)  #   its own stack
    movq  $0x1B, 32(%rsp)           #   ring 3 stack
    iretq

# =====================================================================
# TABLES the chip needs
# =====================================================================
.section .data
.align 16
.global gdt
gdt:                          # the GDT: the kinds of code and data the chip knows about
    .quad 0                   # 0x00 empty (required)
    .quad 0x00209A0000000000  # 0x08 OS code, 64-bit, ring 0
    .quad 0x0000920000000000  # 0x10 OS data, ring 0
    .quad 0x0000F20000000000  # 0x18 app data, ring 3
    .quad 0x0020FA0000000000  # 0x20 app code, 64-bit, ring 3
    .quad 0, 0                # 0x28 the TSS (filled in by arch.h)
gdt_end:
gdtr:
    .word gdt_end - gdt - 1
    .quad gdt

.section .bss
.align 4096
.global pml4, pt0
pml4: .skip 4096              # level 4: 1 entry used
pdpt: .skip 4096              # level 3: 4 entries (4 GB)
pd:   .skip 4096 * 4          # level 2: 2048 entries of 2 MB
pt0:  .skip 4096              # level 1: the first 2 MB, in 4 KB pages

# no executable stack needed
.section .note.GNU-stack,"",@progbits
