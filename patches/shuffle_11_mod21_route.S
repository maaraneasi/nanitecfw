@ Shuffle: mod21 dispatcher, Media Library path "ldr r1,=MusicTypeSelID; movs r0,#0"
@ -> shuffle_route (loads r1/r0 itself, returns to 0x0307aee0 for other items).
@ patch 21 0307aedc
#include "fw.inc"
    .equ    shuffle_route, 0x0307a89c
    fb      shuffle_route
