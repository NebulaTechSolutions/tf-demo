ENTRY(reset_handler)
MEMORY {
    FLASH (rx) : ORIGIN = 0x00400000, LENGTH = 4M
    RAM (rw) : ORIGIN = 0x20400000, LENGTH = 64K
}
_stack_top = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
    /* The boot firmware looks for this image vector table: a mark, "start core 0", a
       reserved word, and where the vector table is (reference manual, 32.5). */
    .boot : {
        LONG(0x5AA55AA5) LONG(1) LONG(0) LONG(ORIGIN(FLASH) + 0x400)
        . = ORIGIN(FLASH) + 0x400;
        KEEP(*(.vectors))
    } > FLASH
    .text : { *(.text*) *(.rodata*) } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) } > FLASH
    .data : {
        . = ALIGN(4); _data_start = .;
        *(.data*)
        . = ALIGN(4); _data_end = .;
    } > RAM AT> FLASH
    _data_load = LOADADDR(.data);
    .bss (NOLOAD) : {
        . = ALIGN(4); _bss_start = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4); _bss_end = .;
    } > RAM
    .init_array : { *(.init_array*) } > FLASH
    ASSERT(SIZEOF(.init_array) == 0, "Static constructors are not supported")
    ASSERT(_bss_end <= _stack_top - 4096, "Reserve 4 KiB for the stack")
}
