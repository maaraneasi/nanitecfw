@ Media Library menu: in the mod22 dispatcher, type 9 takes "beq.w done"
@ after "cmp r4, #9"; send it to library_menu (library_menu_40_mod22_dispatch.S)
@ instead. Type 7: library_menu_44_mod22_route.S.
@ patch 22 0307a9ae
#include "fw.inc"
    .equ    library_menu, 0x0300e7b0
    fbeq library_menu
