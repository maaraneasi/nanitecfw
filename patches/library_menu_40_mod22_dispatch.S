@ Media Library menu: dispatcher (FUN_0307a8dc) cases for the cfw types.
@   7 Recent Albums: MusicTypeSelID 4 (Albums), title 0x8a
@   9 Artists:       MusicTypeSelID 3 (Artists), title 0x88
@ mod23 recognises the lists by their title (recent_albums_50, track_artists_50).
@ Same as the stock path at 0x0307aa2a but with a fixed title; the stock path
@ takes it from the menu table, indexed by type.
@ Lives in unused mod22 data (reloaded with the module), after the menu table
@ and menu_restore (library_menu.patch, library_menu_42_mod22_restore.S).
@ Registers as at 0x0307a9ae: r4 type, r5 0, sb 0x0300c190, r8 &MusicTypeSelID.
@ patch 22 0300e7b0
#include "fw.inc"
    .equ    done,         0x0307ac84    @ dispatcher exit
    .equ    empty,        0x0307aa64    @ stock path, empty library
    .equ    open_browser, 0x0307aa54    @ stock path: post window 2 {0, title} (sp)
library_menu:
    cmp     r4, #7
    beq     1f
    cmp     r4, #9
    fbne done
    movs    r0, #3
    movs    r1, #0x88
    b       2f
1:  movs    r0, #4
    movs    r1, #0x8a
2:  strh.w  r0, [r8]
    ldrh.w  r0, [sb, #0x2e]             @ song count
    cmp     r0, #0
    fbeq empty
    strh.w  r5, [sp]
    strh.w  r1, [sp, #2]
    fb      open_browser
