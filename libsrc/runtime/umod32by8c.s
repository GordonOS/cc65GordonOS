;
; GordonOS fork addition (see NOTICE).
;
; Unsigned 32-bit remainder by an 8-bit divisor: EAX dividend, Y divisor,
; returns the remainder in EAX (A = remainder, upper bytes zero).
;
        .export         umod32by8c
        .import         gos_div32core
        .importzp       sreg

.segment        "CODE"

.proc   umod32by8c
        jsr     gos_div32core
        ldx     #$00
        stx     sreg
        stx     sreg+1
        rts
.endproc
