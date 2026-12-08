/* SQ-02 bootloader (STM32-PORT.md section 13): the linker script of env:stm32-bootloader.
 *
 * Sector 0 (16 KB) holds the vector table, the start-up code (.boot) and a load image of everything else, which the start-up
 * code copies to SRAM before it calls bootloader_main(). The bootloader then runs from SRAM, so that in stage 2 it keeps
 * running while it erases and writes the slots. The last 16 B of the sector hold the bootloader info words (.bl_info,
 * gm_slots::BL_INFO_ADDRESS). The link fails if the code grows into them. */

ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 16K - 16
    BLINFO (r)  : ORIGIN = 0x08003FF0, LENGTH = 16
    RAM (xrw)   : ORIGIN = 0x20000000, LENGTH = 128K
}

_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
    .isr_vector :
    {
        KEEP(*(.isr_vector))
    } > FLASH

    /* Code that runs before the copy: Reset_Handler and the fault handler. Nothing here may read SRAM. */
    .boot :
    {
        . = ALIGN(4);
        KEEP(*(.boot .boot.*))
        . = ALIGN(4);
    } > FLASH

    .ARM.exidx :
    {
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    } > FLASH

    /* Static constructors would never run: the start-up code does not call them. The assertion below keeps them out. */
    .init_array :
    {
        *(.preinit_array*) *(.init_array*) *(.ctors*)
    } > FLASH

    /* Everything else runs from SRAM, loaded from flash. */
    .ram :
    {
        . = ALIGN(4);
        _sram_copy = .;
        *(.text .text.* .gnu.linkonce.t.*)
        *(.glue_7) *(.glue_7t) *(.vfp11_veneer) *(.v4_bx)
        *(.rodata .rodata.* .gnu.linkonce.r.*)
        *(.data .data.* .gnu.linkonce.d.*)
        . = ALIGN(4);
        _eram_copy = .;
    } > RAM AT > FLASH
    _sram_load = LOADADDR(.ram);

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    .bl_info :
    {
        KEEP(*(.bl_info))
    } > BLINFO

    ASSERT(SIZEOF(.init_array) == 0, "the bootloader has a static constructor, and nothing would run it")
    ASSERT(SIZEOF(.bl_info) == 16, "the bootloader info words are missing")
    ASSERT(_ebss + 4K <= _estack, "less than 4 KB of SRAM left for the bootloader's stack")
}
