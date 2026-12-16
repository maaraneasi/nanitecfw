@ Gapless Settings toggle: node-enter value getter (see gapless_menu_10_mod32_cave.S).
@ Stock: ldrh r0, [r4, #0xc]; strh r0, [r4, #0x10]
@ patch 32 0307b490
#include "fw.inc"
    fbl     0x0307b29e
