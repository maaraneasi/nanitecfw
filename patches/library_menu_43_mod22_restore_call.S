@ Media Library menu: mod22_start "bl FUN_0307a84c" -> menu_restore.
@ patch 22 0307a76c
#include "fw.inc"
    .equ    menu_restore, 0x0300e764
    fbl     menu_restore
