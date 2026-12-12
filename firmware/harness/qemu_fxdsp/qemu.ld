/* harness/qemu_fxdsp on QEMU's mps2-an500, laid out like the pedal: code at 0 in a read-only 256 KB "ITCM" with the
 * effect modules' code pool at its top (0x30000..0x40000), the stack in RAM at 0x20000000, everything else in PSRAM
 * from 0x60A00000 (0x60400000..0x60800000: the module RAM; 0x60800000: the module pack, put there by QEMU's loader). */
MEMORY
{
    CODE (rx)  : ORIGIN = 0x00000000, LENGTH = 0x30000
    RAM (rw)   : ORIGIN = 0x20000000, LENGTH = 0x40000
    PSRAM (rw) : ORIGIN = 0x60A00000, LENGTH = 0x00600000
}
ENTRY(reset_handler)
SECTIONS
{
    .vectors : { KEEP(*(.vectors)) } > CODE
    .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > CODE
    .init_array : { __init_array_start = .; KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) __init_array_end = .; } > CODE
    .data : { __data_start = .; *(.data*) . = ALIGN(4); __data_end = .; } > RAM AT > CODE
    __data_load = LOADADDR(.data);
    .bss (NOLOAD) : { . = ALIGN(64); __bss_start = .; *(.bss*) *(COMMON) *(.ocram*) *(.sdram*) *(.tuner*) *(.looper*)
                      . = ALIGN(4); __bss_end = .; } > PSRAM
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) *(.res*) }
    __stack_top = ORIGIN(RAM) + LENGTH(RAM);
    __modcode_start = 0x30000;
    __modcode_end = 0x40000;
    fxpack_z = 0x60800000;             /* (fxdsp_check loads the pack there as it is: "FXPK") */
    fxpack_ram = 0;
}
