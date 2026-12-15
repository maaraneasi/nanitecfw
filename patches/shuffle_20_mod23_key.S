@ Shuffle: mod23 media browser key handler (FUN_0307cc76) fetches the key via
@ "bl 0x03063322" at 0x0307cc7e (shuffle_21_mod23_call.S). When the browser was
@ opened by the main-menu Shuffle item (title 0x85), restore the All Songs title,
@ put the cursor on a random song and report the select key, so the stock path
@ starts playback (mod24) with shuffle already on.
@ Cave: after recent_setup in the unreferenced 0x0307b130..0x0307b2ad.
@ patch 23 0307b150
#include "fw.inc"
    .equ    get_key, 0x03063322
shuffle_key:
    push    {r4, lr}
    fbl     get_key
    ldr     r1, =0x0300e7f4             @ browser title string id
    ldrh    r2, [r1]
    cmp     r2, #0x85
    bne     1f
    movs    r2, #0x5a                   @ "All Songs"
    strh    r2, [r1]
    ldr     r4, =0x0300ea58             @ cursor: [0] count, [1] top, [5] level, [6] index
    ldrh    r1, [r4]
    cbz     r1, 1f
    ldr     r2, =0x0300c170             @ 10 ms ticks
    ldr     r0, [r2]
    ldr     r2, =0xe000e018             @ SysTick current value: sub-tick entropy
    ldr     r2, [r2]
    eor     r0, r0, r2
    udiv    r2, r0, r1
    mls     r0, r2, r1, r0
    strh    r0, [r4, #0xc]              @ index = random % count
    ldr     r0, =0x40000040             @ select key
1:  pop     {r4, pc}
    .ltorg
