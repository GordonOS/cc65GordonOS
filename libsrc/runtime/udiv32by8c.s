;
; GordonOS fork addition (see NOTICE).
;
; Unsigned 32-bit division by an 8-bit divisor: EAX dividend, Y divisor,
; returns the quotient in EAX.
;
        .export         udiv32by8c
        .import         gos_div32core
        .importzp       sreg, tmp1, tmp2, tmp3, tmp4

.segment        "CODE"

.proc   udiv32by8c
        jsr     gos_div32core
        lda     tmp4
        sta     sreg+1
        lda     tmp3
        sta     sreg
        lda     tmp1
        ldx     tmp2
        rts
.endproc
