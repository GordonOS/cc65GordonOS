;
; GordonOS fork addition (see NOTICE).
;
; Signed integer division/remainder by a positive 8-bit constant.
; Input dividend in AX (16-bit) or EAX (32-bit), divisor in Y (2..255);
; results follow the C truncation-towards-zero semantics: the quotient is
; negated when the dividend is negative, the remainder keeps the dividend's
; sign.
;
        .export         sdiv16by8c, smod16by8c
        .export         sdiv32by8c, smod32by8c
        .import         udiv16by8c, umod16by8c, udiv32by8c, umod32by8c
        .import         negax, negeax
        .importzp       ptr2, ptr4, sreg, tmp1, tmp2, tmp3

.segment        "CODE"

.proc   sdiv16by8c
        sty     ptr4
        sta     tmp1
        stx     tmp2
        ldy     #$00
        sty     tmp3
        bit     tmp2
        bpl     @L0
        ldy     #$01
        sty     tmp3
        lda     tmp1
        ldx     tmp2
        jsr     negax
        sta     tmp1
        stx     tmp2
@L0:    lda     tmp1
        ldx     tmp2
        ldy     ptr4
        jsr     udiv16by8c
        ldy     tmp3
        beq     @L1
        jsr     negax
@L1:    rts
.endproc

.proc   smod16by8c
        sty     ptr4
        sta     tmp1
        stx     tmp2
        ldy     #$00
        sty     tmp3
        bit     tmp2
        bpl     @L0
        ldy     #$01
        sty     tmp3
        lda     tmp1
        ldx     tmp2
        jsr     negax
        sta     tmp1
        stx     tmp2
@L0:    lda     tmp1
        ldx     tmp2
        ldy     ptr4
        jsr     umod16by8c
        ldy     tmp3
        beq     @L1
        jsr     negax
@L1:    rts
.endproc

.proc   sdiv32by8c
        sty     ptr4
        ldy     #$00
        sty     ptr2
        bit     sreg+1
        bpl     @L0
        ldy     #$01
        sty     ptr2
        jsr     negeax
@L0:    ldy     ptr4
        jsr     udiv32by8c
        ldy     ptr2
        beq     @L1
        jsr     negeax
@L1:    rts
.endproc

.proc   smod32by8c
        sty     ptr4
        ldy     #$00
        sty     ptr2
        bit     sreg+1
        bpl     @L0
        ldy     #$01
        sty     ptr2
        jsr     negeax
@L0:    ldy     ptr4
        jsr     umod32by8c
        ldy     ptr2
        beq     @L1
        jsr     negeax
@L1:    rts
.endproc
