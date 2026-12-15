@ Shuffle: mod23 key handler "bl 0x03063322" -> shuffle_key.
@ patch 23 0307cc7e
#include "fw.inc"
    .equ    shuffle_key, 0x0307b150
    fbl     shuffle_key
