;
; GordonOS fork addition (see NOTICE).
;
; Remainder-only variant of the 8-bit restoring step: divides
; (A * 256 + ptr1) by ptr4 with A < ptr4 and returns the remainder in A.
; The quotient is discarded, so the per-bit quotient-bit store is omitted.
;
        .export         gos_mod8, umod8r, udiv8r
        .importzp       ptr1, ptr4
        .import         gos_div8

.segment        "CODE"

.proc   gos_mod8
        ldy     #$02
@L0:    asl     ptr1
        rol     a
        bcs     @S1
        cmp     ptr4
        bcc     @Q1
@S1:    sbc     ptr4
@Q1:    asl     ptr1
        rol     a
        bcs     @S2
        cmp     ptr4
        bcc     @Q2
@S2:    sbc     ptr4
@Q2:    asl     ptr1
        rol     a
        bcs     @S3
        cmp     ptr4
        bcc     @Q3
@S3:    sbc     ptr4
@Q3:    asl     ptr1
        rol     a
        bcs     @S4
        cmp     ptr4
        bcc     @Q4
@S4:    sbc     ptr4
@Q4:    dey
        bne     @L0
        rts
.endproc

; Entry used by the compiler: A = initial remainder (< divisor), ptr1 = low
; dividend byte, Y = divisor.  Returns A = remainder, X = 0.
.proc   umod8r
        sty     ptr4
        jsr     gos_mod8
        ldx     #$00
        rts
.endproc

; Entry used by the compiler: A = initial remainder (< divisor), ptr1 = low
; dividend byte, Y = divisor.  Returns A = remainder, ptr1 = quotient byte.
.proc   udiv8r
        sty     ptr4
        jsr     gos_div8
        rts
.endproc
