;
; GordonOS fork addition (see NOTICE).
;
; Unsigned 16-bit remainder by an 8-bit divisor: AX dividend, Y divisor,
; returns the remainder in AX (A = remainder, X = 0).
;
        .export         umod16by8c
        .import         gos_div8
        .importzp       ptr1, ptr4, tmp1

.segment        "CODE"

.proc   umod16by8c
        sty     ptr4                    ; divisor
        stx     ptr1                    ; high dividend byte
        sta     tmp1                    ; low dividend byte
        lda     #$00
        jsr     gos_div8
        ldy     tmp1
        sty     ptr1                    ; low dividend byte
        jsr     gos_div8
        ldx     #$00
        rts
.endproc
