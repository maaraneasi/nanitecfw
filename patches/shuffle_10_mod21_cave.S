@ Shuffle: mod21 code cave in FUN_0307a852..0x0307a989, the never-called
@ "UNICODEXDIC" writer: 6-entry icon table, shuffle icon, shuffle_route and
@ strip_extra (0x0307a854..0x0307a95b). V3.0.0's mod21 message handler calls 0x0307a898 (a "b" into the
@ writer's tail at 0x0307a95c) on msg 0x19a, which nothing posts (V1.7.0
@ called an empty function there); that branch and the tail stay as they are.
@ patch 21 0307a854
#include "fw.inc"
    .equ    media_library, 0x0307aee0   @ dispatcher: strh r0,[MusicTypeSelID]; open window 1
    .equ    open_window,   0x0307aeea   @ dispatcher: bl FUN_0306bbca(r0, r1); return 1
icon_table:                             @ stock 5 (mod00 0x03004164) + shuffle
    .word   0x03072f63, 0x03072f13, 0x03072ec3, 0x03072eeb, 0x03072f3b, shuffle_icon - _patch_start + PATCH_BASE
shuffle_icon:                           @ 20x16, 1 bpp, page-major: byte (y>>3)*20+x, bit y&7
    @ ....................
    @ ...............#....
    @ ...............##...
    @ ..####........####..
    @ ......#......#.##...
    @ .......#....#..#....
    @ ........#..#........
    @ .........##.........
    @ .........##.........
    @ ........#..#........
    @ .......#....#..#....
    @ ......#......#.##...
    @ ..####........####..
    @ ...............##...
    @ ...............#....
    @ ....................
    .byte   0x00,0x00,0x08,0x08,0x08,0x08,0x10,0x20,0x40,0x80,0x80,0x40,0x20,0x10,0x08,0x3e,0x1c,0x08,0x00,0x00
    .byte   0x00,0x00,0x10,0x10,0x10,0x10,0x08,0x04,0x02,0x01,0x01,0x02,0x04,0x08,0x10,0x7c,0x38,0x10,0x00,0x00

    .org    0x44                        @ 0x0307a898: stock "b 0x0307a95c", target of the msg 0x19a call
    .short  0xe060
    .align  2
    .org    0x48                        @ shuffle_route = 0x0307a89c (shuffle_11_mod21_route.S)
@ Replaces "ldr r1,=MusicTypeSelID; movs r0,#0" at 0x0307aedc (shuffle_11_mod21_route.S).
@ Item 5: play mode shuffle, then the media browser on All Songs with title
@ 0x85; mod23's shuffle_key (shuffle_20_mod23_key.S) picks and plays a random song.
shuffle_route:
    ldr     r1, =0x0300c4ae             @ MusicTypeSelID
    ldr     r2, =0x0300e6f0             @ main-menu cursor
    ldrh    r2, [r2]
    cmp     r2, #5
    bne     1f
    ldr     r3, =0x0300c190             @ settings / library counters
    ldrh    r0, [r3, #0x2e]             @ songs in the library (what mod22 checks; +0x30
    cbz     r0, 1f                      @ keeps the old count after a refresh that found none)
    ldrb    r0, [r3, #0xe]              @ current volume
    ldrb    r2, [r3, #0xf]              @ volume the library was built from
    cmp     r0, r2
    bne     1f                          @ mod22 remounts / shows "empty" first: take the stock path
    movs    r0, #1
    strh    r0, [r1]                    @ MusicTypeSelID = All Songs
    strb    r0, [r3, #0x6f]             @ play order: shuffle
    ldrb    r0, [r3, #0x6d]
    and     r0, r0, #4                  @ keep folder-jump bit
    orr     r0, r0, #3                  @ play mode: shuffle
    strb    r0, [r3, #0x6d]
    movw    r0, #0x113                  @ same messages as Music Settings > Shuffle Play
    fbl     msg_post
    movw    r0, #0x114
    fbl     msg_post
    ldr     r1, =0x0300c5be             @ cleared by mod22 before opening the browser
    movs    r0, #0
    strb    r0, [r1]
    strh    r0, [sp]
    movs    r0, #0x85
    strh    r0, [sp, #2]                @ window 2 {0, title 0x85}
    mov     r1, sp
    movs    r0, #2
    fb      open_window
1:  movs    r0, #0
    fb      media_library
    .ltorg

@ The main menu draws a fixed strip of items base-2..base+2 around base = 2
@ (state byte +0xa never changes: the paint loop exits before updating it) and
@ selects by sliding the strip (x = (4 - sel) * 25 + 4). A sixth item is never
@ drawn, so before the selection highlight (bl 0x305082e, both in the slide
@ loop and in the final frame: shuffle_12/13_mod21_strip.S) draw base+3 at x+75.
    .org    0xc0                        @ strip_extra = 0x0307a914
strip_extra:
    push    {r0-r6, lr}
    ldr     r4, =0x030048e8             @ strip state: +0 y, +2 x, +0xa base item
    ldrb    r2, [r4, #0xa]
    adds    r2, r2, #3
    cmp     r2, #6
    bhs     1f
    ldrsh.w r0, [r4, #2]
    adds    r0, r0, #75
    ldrsh.w r1, [r4]
    adr     r3, icon_table
    fbl     0x03050a54                  @ draw icon table[r2] at (r0, r1)
1:  pop     {r0-r6, lr}
    fb      0x0305082e
    .ltorg
    .org    0x108                       @ 0x0307a95c: writer tail, still reachable (fails if overrun)
