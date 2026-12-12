/* The module sandbox test (main.c) on QEMU's mps2-an500 (Cortex-M7), laid out like the pedal: code at 0 in a
 * read-only 256 KB "ITCM" with the module area at its top, RAM at 0x20000000 ("DTCM"), module RAM 0x60100000. */
MEMORY
{
    CODE (rx) : ORIGIN = 0x00000000, LENGTH = 0x30000      /* 0x30000..0x40000: the module area */
    RAM (rw)  : ORIGIN = 0x20000000, LENGTH = 0x40000
}
ENTRY(reset_handler)
SECTIONS
{
    .vectors : { KEEP(*(.vectors)) } > CODE
    .victim 0x1000 : { KEEP(*(.text.victim)) } > CODE      /* a firmware function at a known address (crimes.h) */
    .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > CODE
    .sentinel 0x20000000 (NOLOAD) : { *(.sentinel) } > RAM  /* what the crimes try to write (crimes.h) */
    .data : { __data_start = .; *(.data*) . = ALIGN(4); __data_end = .; } > RAM AT > CODE
    __data_load = LOADADDR(.data);
    .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
    __stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
