/* Linker script for MTKB60BLE (STM32F401RBT6, 256 KB Flash) with Plum UF2 Bootloader 0.0.1.
 *
 * Flash map (256 KB verified):
 *   0x08000000 - 0x0800BFFF : PlumBootloader + reserved sectors (Sectors 0..2, 48 KB) - DO NOT TOUCH
 *   0x0800C000 - 0x0800FFFF : Emulated EEPROM / NV config (Sector 3, 16 KB)
 *   0x08010000 - 0x0803FFFF : Application firmware (Sectors 4..5, 192 KB)
 *
 * SRAM map (64 KB total):
 *   0x20000000 - 0x2000FBEF : Application SRAM + stack
 *   0x2000FC00              : PlumBootloader jump magic (0xC220B134)
 */

ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08010000, LENGTH = 192K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 64496 /* 64K - 1040 bytes reserved >= 0x2000FBF0 */
}

_estack = 0x2000FBF0;

SECTIONS
{
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } > FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.rodata)
        *(.rodata*)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
        _etext = .;
    } > FLASH

    _sidata = LOADADDR(.data);

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH

    .bss :
    {
        . = ALIGN(4);
        _sbss = .;
        __bss_start__ = _sbss;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
        __bss_end__ = _ebss;
    } > RAM

    ._user_heap_stack :
    {
        . = ALIGN(8);
        PROVIDE(end = .);
        PROVIDE(_end = .);
        . = . + 0x800; /* minimum 2 KB stack reserve check */
        . = ALIGN(8);
    } > RAM

    /DISCARD/ :
    {
        libc.a(*)
        libm.a(*)
        libgcc.a(*)
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}
