@ Media Library menu: in the mod22 dispatcher, types 7 and 0xc take the
@ "b.w done" after "cmp r4, #0xa"; send them to library_menu
@ (library_menu_40_mod22_dispatch.S), which ends in done for anything but 7/9.
@ patch 22 0307a9b8
#include "fw.inc"
    .equ    library_menu, 0x0300e7b0
    fb      library_menu
