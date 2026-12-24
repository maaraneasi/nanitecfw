@ Entry points of play/artist.c (minimal mode), reached from minimal/artist_*.S.
    .syntax unified
    .thumb
    .text

@ key driver (minimal/keys_*.S): previous / next artist, then the driver's exit
    .global gl_art_next
    .type gl_art_next, %function
gl_art_next:
    movs    r0, #1
    b       1f
    .global gl_art_prev
    .type gl_art_prev, %function
gl_art_prev:
    mov     r0, #-1
1:  bl      gl_art_jump
    ldr     ip, =0x03063c5d
    bx      ip

@ mod33 0x0308378e, every music service pass; displaced: ldr.w r11, =0x0300c03a
    .global gl_art_pass
    .type gl_art_pass, %function
gl_art_pass:
    push    {r0, r1, r2, r3, ip, lr}
    bl      gl_art_adopt
    pop     {r0, r1, r2, r3, ip, lr}
    ldr     r11, =0x0300c03a
    ldr     ip, =0x03083793
    bx      ip
    .ltorg
