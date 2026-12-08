/*
 * lm3s6965.ld —— QEMU lm3s6965evb 链接脚本
 *
 * Flash 0x00000000 起 256K，SRAM 0x20000000 起 64K（与 QEMU 机型一致）。
 * .data 的 LMA 放在 Flash、VMA 放在 RAM，由 startup.c 的 Reset_Handler 搬运。
 */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 256K
    SRAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}

_estack = ORIGIN(SRAM) + LENGTH(SRAM);

SECTIONS
{
    .isr_vector :
    {
        KEEP(*(.isr_vector))
    } > FLASH

    .text :
    {
        *(.text*)
        *(.rodata*)
        KEEP(*(.init))
        KEEP(*(.fini))
    } > FLASH

    .ARM.exidx :
    {
        *(.ARM.exidx*)
    } > FLASH

    _sidata = LOADADDR(.data);

    .data :
    {
        _sdata = .;
        *(.data*)
        _edata = .;
    } > SRAM AT > FLASH

    .bss (NOLOAD) :
    {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        _ebss = .;
    } > SRAM

    .heap_stack (NOLOAD) :
    {
        . = ALIGN(8);
        _end = .;
    } > SRAM
}
