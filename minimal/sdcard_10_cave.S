@ Minimal mode: use the SD card when one is in. Stock boot always mounts
@ internal storage (volume 2); only inserting a card, or a menu, selects the
@ card (volume 4). Runs right after the boot mount; if the card does not mount,
@ internal storage is mounted again. Do NOT do this by changing boot's
@ constant 2: its mount-failure path writes a partition table.
@ Cave: FUN_030562e0, which nothing references.
@ patch 0 030562e0
#include "fw.inc"
    .equ    mount, 0x0305ae1f       @ (volume) -> 0 on success
    ldrb    r0, [r5, #14]           @ r5 = settings (0x0300c190)
    cmp     r0, #4
    beq     2f
    movs    r0, #4
    fbl     mount
    cbnz    r0, 1f
    movs    r0, #4
    strb    r0, [r5, #14]
    b       2f
1:  movs    r0, #2                  @ no card, or it did not mount
    fbl     mount
2:  ldrb.w  r0, [r5, #576]          @ displaced
    fb      0x0307b6dc
