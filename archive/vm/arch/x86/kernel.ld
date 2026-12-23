/* arch/x86/kernel.ld - tells the builder where our OS goes in memory (x86) */
ENTRY(pvh_start)
PHDRS { all PT_LOAD FLAGS(7); note PT_NOTE; }
SECTIONS {
    . = 0x100000;              /* x86: we live at 1 MB (lower memory is for old PC stuff) */
    _start = .;
    .text : { *(.text.boot) *(.text*) } :all
    text_end = .;              /* end of the code (used by the "size" command) */
    .note : { *(.note.pvh) } :all :note
    .rodata : { *(.rodata*) } :all
    . = ALIGN(4096);           /* x86 walls work in 4 KB pages */
    rodata_end = .;            /* the app may read + run everything up to here */
    .data : { *(.data*) } :all
    data_end = .;              /* end of code + data (what gets loaded) */

    /* THE APP'S ROOM: the only memory the app on core 1 may write */
    .app (NOLOAD) : ALIGN(4096) {
        app_start = .;
        *(.bss.app*)
        . = ALIGN(16);
        . += 4096;             /* the app's stack */
        app_stack_top = .;
        . = ALIGN(4096);
        app_end = .;
    } :all

    .bss (NOLOAD) : { *(.bss*) *(COMMON) } :all
    kernel_end = .;            /* end of the whole OS in memory */
    . = ALIGN(16);
    . += 4096 * 4;             /* room for 4 cores' stacks */
    stack_top = .;

    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note.gnu*) *(.note.GNU*) }
}
