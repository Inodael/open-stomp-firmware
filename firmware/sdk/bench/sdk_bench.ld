/* tests/sdk_cost.py's bench: everything in one RAM the emulator maps */
ENTRY(bench_setup)
MEMORY { RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 8M }
SECTIONS {
    .text : { *(.text*) *(.rodata*) } > RAM
    .data : { *(.data*) } > RAM
    .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) __bss_end = .; } > RAM
}
