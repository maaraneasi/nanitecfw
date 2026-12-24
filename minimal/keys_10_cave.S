@ Minimal mode button remap, all in the key driver. Cave: FUN_03064b32, which
@ nothing references (0x03064b34..0x03064b75). Three entries, all leaving
@ through the driver's exit:
@   +0x00  power double press: returns 0x60000004 (stock display cycle)
@   +0x08  left double press: previous artist while a song plays
@   +0x16  driver exit: a long press of play/pause (0x20000040) toggles the
@          firmware hold, with the events the power double press used to send
@ patch 0 03064b34
#include "fw.inc"
#include "play_syms.inc"
    str.w   r5, [r9, #0x10]         @ power clicks handled
    ldr     r4, =0x60000004
    b       3f

    ldrb.w  r0, [r10]               @ the test the favourite double press uses
    cmp     r0, #1
    bne     2f
    fb      gl_art_prev
2:  mov     r4, r1                  @ displaced

3:  sub.w   r0, r4, #0x20000000
    cmp     r0, #0x40
    bne     4f
    ldr     r0, =0x0300bec0
    ldrb    r0, [r0, #7]            @ hold flag
    cmp     r0, #0
    ite     ne
    movne   r0, #3                  @ unlock
    moveq   r0, #4                  @ lock
    fbl     0x03050444
    movs    r4, #0
4:  ldrb    r0, [r7]                @ displaced
    cmp     r0, #1
    fb      0x03063c60
    .ltorg
