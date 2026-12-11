/* SPDX-License-Identifier: MIT */
/* APP_ORIGIN is set to 0x60020000 for Play RT or 0x60030000 for Play+. */
ENTRY(Reset_Handler)
MEMORY {
    FLASH (rx) : ORIGIN = APP_ORIGIN, LENGTH = 0x100000
    DTCM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x58000
    OCRAM (rwx) : ORIGIN = 0x20200000, LENGTH = 512K
}
_stack_top = ORIGIN(DTCM) + LENGTH(DTCM);
SECTIONS {
    .isr_vector ORIGIN(FLASH) : ALIGN(1024) {
        KEEP(*(.isr_vector))
    } > FLASH
    .text : ALIGN(4) {
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH
    /* Reserve a DTCM mailbox for emulator boot observations. */
    .mailbox ORIGIN(DTCM) (NOLOAD) : ALIGN(4) {
        . = . + 0x40;
    } > DTCM
    _sidata = LOADADDR(.data);
    .data : ALIGN(4) {
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > DTCM AT > FLASH
    .bss (NOLOAD) : ALIGN(4) {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > DTCM
    .dma_buffer (NOLOAD) : ALIGN(32) {
        *(.dma.buffer*)
        . = ALIGN(32);
    } > OCRAM
    ASSERT(_stack_top > _ebss, "DTCM overflow")
}
