;
; GordonOS fork addition (see NOTICE).
;
; Shared 32-bit/8-bit byte-wise division core.  Input EAX = dividend,
; ptr4 = divisor; returns tmp1..tmp4 = quotient bytes (low..high),
; A = remainder.
;
        .export         gos_div32core
        .import         gos_div8
        .importzp       ptr1, ptr4, sreg, tmp1, tmp2, tmp3, tmp4

.segment        "CODE"

.proc   gos_div32core
        sty     ptr4
        sta     tmp1
        stx     tmp2
        lda     sreg
        sta     tmp3
        lda     sreg+1
        sta     tmp4

        lda     tmp4
        sta     ptr1
        lda     #$00
        jsr     gos_div8
        ldy     ptr1
        sty     tmp4

        ldy     tmp3
        sty     ptr1
        jsr     gos_div8
        ldy     ptr1
        sty     tmp3

        ldy     tmp2
        sty     ptr1
        jsr     gos_div8
        ldy     ptr1
        sty     tmp2

        ldy     tmp1
        sty     ptr1
        jsr     gos_div8
        ldy     ptr1
        sty     tmp1
        rts
.endproc
