;
; GordonOS fork addition (see NOTICE).
;
; Shared 8-bit restoring-division step for the constant-divisor helpers.
; Divides (A * 256 + ptr1) by ptr4, with A < ptr4; Y is the bit counter.
; Returns A = remainder, ptr1 = quotient byte.
;
        .export         gos_div8
        .importzp       ptr1, ptr4

.segment        "CODE"

.proc   gos_div8
        ldy     #$08
@L0:    asl     ptr1
        rol     a
        bcs     @L1
        cmp     ptr4
        bcc     @L2
@L1:    sbc     ptr4
        inc     ptr1
@L2:    dey
        bne     @L0
        rts
.endproc
