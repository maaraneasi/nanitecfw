@ Recent Albums / faster scan: mod05 refresh driver runs the CFW blob.
@ Stock 0x0307a80e..0x0307a839: load mod39, walk, RECORD pass, r5 = ticks,
@ progress(1), load mod40, sort(r4 + 0x2e, *r8). The blob is staged inside
@ mod40, so load mod40 first, copy the blob to RAM, and let cfw_scan run the
@ same sequence. r5 only feeds the stock timing printf after the refresh.
@ patch 5 0307a80e
#include "fw.inc"
#include "syms.inc"
    .equ    resume, 0x0307a83a
    movs    r1, #7
    movs    r0, #0x28
    fbl     load_module
    fbl     cfw_stub
    mov     r0, r4              @ library counters (0x0300c190)
    ldr.w   r1, [r8]            @ DB base sector
    fbl     cfw_scan
    ldr     r5, [r7]            @ ticks (0x0300c170)
    fb      resume
