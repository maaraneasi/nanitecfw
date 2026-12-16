@ Gapless: load the resident playback module (table entry 35, play/) each
@ time the music service starts, then run stock MusicInit.
@
@ The service descriptor in mod33 data (0x03023080: id 0xa, init 0x03083387,
@ service 0x03083771, deinit 0x03083fc9) is the only reference to MusicInit;
@ patches/gapless.patch points its init word here instead.
@
@ Cave: 0x03082f24..0x03082f83 holds three small mod33 functions with no
@ reference anywhere in the image (tools/xrefs.py; no pointer words either).
@ patch 33 03082f24
#include "fw.inc"
#include "play_syms.inc"
    .equ    music_init, 0x03083386
    push    {r0, r1, r2, r3, r4, lr}
    movs    r1, #5              @ code + bss (data rides in the code segment)
    movs    r0, #PLAY_MODULE
    fbl     load_module
    fbl     gl_init
    pop     {r0, r1, r2, r3, r4, lr}
    fb      music_init
