@ Shuffle: main-menu paint, selection highlight after drawing the icon strip -> strip_extra (draws item base+3).
@ patch 21 0307b7c2
#include "fw.inc"
    .equ    strip_extra, 0x0307a914
    fbl     strip_extra
