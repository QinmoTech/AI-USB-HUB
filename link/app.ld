/* 应用链接脚本：从 0x3800 开始（bootloader 之后），最多 18KB
 * 其余与 boot.ld 相同，只是 FLASH 起点和长度不同。
 */

ENTRY(_start)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00003800, LENGTH = 18K
    RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 10K
}

PROVIDE(_eusrstack = ORIGIN(RAM) + LENGTH(RAM));

SECTIONS
{
    .init : { *(.init) } >FLASH

    .vector :
    {
        _vector_base = .;
        *(.vector)
    } >FLASH

    .text :
    {
        *(.text) *(.text.*)
        . = ALIGN(4);
    } >FLASH

    .rodata :
    {
        *(.rodata) *(.rodata.*) *(.srodata) *(.srodata.*)
        . = ALIGN(4);
    } >FLASH

    .data :
    {
        _data_vma = .;
        *(.data) *(.data.*) *(.sdata) *(.sdata.*)
        . = ALIGN(4);
        _edata = .;
        PROVIDE(__global_pointer$ = . + 0x800);
    } >RAM AT> FLASH

    _data_lma = LOADADDR(.data);

    .bss :
    {
        _sbss = .;
        *(.sbss) *(.sbss.*) *(.bss) *(.bss.*) *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } >RAM

    _end = _ebss;
    _heap_end = _eusrstack - 0x400;

    /DISCARD/ : { *(.comment) *(.eh_frame) *(.note.*) }
}
