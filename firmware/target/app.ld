/* SPDX-License-Identifier: GPL-3.0-only */
/* Derived from Felucca app.ld, Copyright (C) 2026 Leo Kuroshita.
 * Layout deliberately matches the surveyed synth application's SRAM split. */
MEMORY
{
    XIP (rx)     : ORIGIN = 0x02000120, LENGTH = 0x8dfbc
    RAMTEXT (rwx): ORIGIN = 0x01c00000, LENGTH = 0x6000
    RAM (rwx)   : ORIGIN = 0x01c08000, LENGTH = 72K
    POOL (rw)   : ORIGIN = 0x01c1a000, LENGTH = 0x5a000
    NOINIT (rw) : ORIGIN = 0x01c7c000, LENGTH = 0x3d50
}
SECTIONS
{
    .text : { KEEP(*(.text.crt0)) *(.text*) *(.rodata*) . = ALIGN(4); } > XIP
    .ram_text : { _rt_start = .; *(.ram_text*) . = ALIGN(4); _rt_end = .; } > RAMTEXT AT > XIP
    _rt_load = LOADADDR(.ram_text);
    .data : { _data_start = .; *(.data*) *(.sdata*) . = ALIGN(4); _data_end = .; } > RAM AT > XIP
    _data_load = LOADADDR(.data);
    .bss (NOLOAD) : { _bss_start = .; *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(4); _bss_end = .; } > RAM
    .pool (NOLOAD) : { _pool_start = .; *(.pool*) . = ALIGN(4); _pool_end = .; } > POOL
    .noinit (NOLOAD) : { *(.noinit*) } > NOINIT
    _ustack_top = 0x01c7a000;
    _sstack_top = 0x01c7c000;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
