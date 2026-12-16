/*
 * Resident playback module (gapless): firmware module table entry 35.
 *
 * Loaded by the music service's init (patches/gapless_10_mod33_init.S) with
 * load_module(35, 5): the loader copies the code segment from flash to RAM and
 * zeroes .bss. Initialised data rides in the code segment; there is no copy
 * stub. The bytes are staged in flash inside mod40's zero area (mod40 exec
 * 0x03085148, its first sort buffer, cleared by mod40 before use) and the
 * table entry points there (tools/build_play.sh).
 *
 * RAM 0x03093400.. is used only by mod40 and the refresh blob, which never run
 * while the music service (mod33) is loaded: mod40/mod39 overwrite mod33.
 */
MEMORY
{
    RAM (rwx) : ORIGIN = 0x03093400, LENGTH = 0x2000
}

ENTRY(gl_init)

SECTIONS
{
    .text : ALIGN(4)
    {
        __play_start = .;
        KEEP(*(.text.entry))
        *(.text*)
        *(.rodata*)
        *(.data*)
        . = ALIGN(4);
        __play_end = .;
    } > RAM

    .bss (NOLOAD) : ALIGN(4)
    {
        __play_bss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __play_bss_end = .;
    } > RAM

    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) *(.note*) }
}

ASSERT(__play_bss_end <= 0x03095400, "playback module does not fit its RAM")
