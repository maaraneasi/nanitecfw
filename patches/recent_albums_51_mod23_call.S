@ Recent Albums / Track Artists: mod23 FUN_0307b2d6 "bl FUN_0307c624" ->
@ artist_setup (track_artists_50_mod23_setup.S), which runs recent_setup.
@ patch 23 0307b2da
#include "fw.inc"
    .equ    artist_setup, 0x0307b198
    fbl     artist_setup
