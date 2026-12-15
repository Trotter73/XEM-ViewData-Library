/* Layout for elf2hunk: one code hunk (code + read-only + initialised data),
 * one BSS hunk.  Distinct fake bases let the converter work out which hunk
 * every 32-bit absolute relocation points into. */
OUTPUT_FORMAT("elf32-m68k")
ENTRY(_start_guard)
SECTIONS
{
	. = 0x10000000;
	.text : {
		*(.text.start)       /* moveq #-1,d0 ; rts  - first in the file */
		*(.text.rt)          /* RomTag right at the start of the hunk   */
		*(.text .text.*)
		*(.rodata .rodata.* .rodata1)
		. = ALIGN(4);
		*(.data .data.* .sdata .sdata.*)
		. = ALIGN(4);
	}
	. = 0x30000000;
	.bss : {
		*(.bss .bss.* COMMON)
		. = ALIGN(4);
	}
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) *(.debug*) }
}
