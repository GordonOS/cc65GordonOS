;
; GordonOS fork addition (see NOTICE).
;
; Unsigned 16-bit division by an 8-bit divisor: AX dividend, Y divisor,
; returns the quotient in AX.  No C stack access or register save needed.
;
        .export         udiv16by8c
        .import         gos_div8
        .importzp       ptr1, ptr4, tmp1

.segment        "CODE"

.proc   udiv16by8c
        sty     ptr4                    ; divisor
        stx     ptr1                    ; high dividend byte
        sta     tmp1                    ; low dividend byte
        lda     #$00
        jsr     gos_div8
        ldx     ptr1                    ; high quotient
        ldy     tmp1
        sty     ptr1                    ; low dividend byte
        jsr     gos_div8
        lda     ptr1                    ; low quotient
        rts
.endproc
