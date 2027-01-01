ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  . = 0x1000;
  .text : { KEEP(*(.text.start)) *(.text .text.*) } :text
  .rodata : { *(.rodata .rodata.*) }
  . = ALIGN(16);
  .data : { *(.data .data.*) } :data
  .got : { *(.got.plt) *(.igot.plt) *(.got) *(.igot) } :data
  .bss (NOLOAD) : {
    . = ALIGN(4);
    __bss_start = .;
    *(.bss .bss.* COMMON)
    . = ALIGN(4);
    __bss_end = .;
  }
  ASSERT(__bss_end < 0x60000, "insufficient stack")
  /DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) }
}
