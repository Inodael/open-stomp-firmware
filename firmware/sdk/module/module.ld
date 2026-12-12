/* An effect module (sdk/os/osfx_abi.h): code and constants linked at 0, data at OSFX_DATA_BASE. Linked with -q:
 * tools/osfx.py build reads the relocations left in the file and lists the words the pedal moves when loading. */
ENTRY(osfx_entry)
SECTIONS
{
    .text 0 : { KEEP(*(.text.osfx_entry)) *(.text*) *(.rodata*) . = ALIGN(8); }
    .data 0x10000000 : { *(.data*) . = ALIGN(8); }
    .bss ALIGN(ADDR(.data) + SIZEOF(.data), 64) : { *(.bss*) *(COMMON) . = ALIGN(8); }   /* (after .data, even an empty one) */
    .init_array : { KEEP(*(.init_array*)) }           /* must be empty: build refuses a module with one */
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.ARM.attributes) *(.comment) *(.fini_array*) }
}
