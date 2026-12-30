/* A block's editor as an image that runs wherever it is copied (sdk/wvui_image.h; tools/wvfx.py): code and constants
   in one piece from 0, its header's place first. An editor keeps what changes in its state, so anything in .data or
   .bss is refused. */
ENTRY(WVUI_ENTRY)

SECTIONS
{
  .image 0x00000000 : ALIGN(8)
  {
    LONG(0) LONG(0) LONG(0) LONG(0) LONG(0) LONG(0)
    *(.text .text.*)
    *(.rodata .rodata.*)
    . = ALIGN(4);
  }

  .changes 0x20000000 :
  {
    *(.data .data.*)
    *(.bss .bss.* COMMON)
  }

  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) *(.init_array*) *(.fini_array*) }
}