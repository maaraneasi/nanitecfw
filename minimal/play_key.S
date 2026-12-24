@ Minimal mode: Now Playing reads keys through play/artist.c, which wipes the
@ screen when the hold animation starts.
@ patch 27 0307cfae
#include "fw.inc"
#include "play_syms.inc"
    fbl     gl_art_key
