;
; GordonOS fork addition (see NOTICE).
;
; Shared 32-bit/8-bit byte-wise division core.  Input EAX = dividend,
; ptr4 = divisor; returns tmp1..tmp4 = quotient bytes (low..high),
; A = remainder.  Leading zero dividend bytes are skipped, so values
; that fit 8/16/24 bits avoid the corresponding division steps.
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
        beq     @Zero4
        sta     ptr1
        lda     #$00
        jsr     gos_div8
        ldy     ptr1
        sty     tmp4
        ; Fall through: remainder is in A, process lower bytes.
@Proc3: ldy     tmp3
        sty     ptr1
        jsr     gos_div8
        ldy     ptr1
        sty     tmp3
@Proc2: ldy     tmp2
        sty     ptr1
        jsr     gos_div8
        ldy     ptr1
        sty     tmp2
@Proc1: ldy     tmp1
        sty     ptr1
        jsr     gos_div8
        ldy     ptr1
        sty     tmp1
        rts

@Zero4: sta     tmp4            ; A = 0, quotient high byte = 0
        lda     tmp3
        beq     @Zero3
        sta     ptr1
        lda     #$00
        jsr     gos_div8
        ldy     ptr1
        sty     tmp3
        jmp     @Proc2
@Zero3: sta     tmp3
        lda     tmp2
        beq     @Zero2
        sta     ptr1
        lda     #$00
        jsr     gos_div8
        ldy     ptr1
        sty     tmp2
        jmp     @Proc1
@Zero2: sta     tmp2
        lda     tmp1
        beq     @Zero1
        sta     ptr1
        lda     #$00
        jsr     gos_div8
        ldy     ptr1
        sty     tmp1
        rts
@Zero1: sta     tmp1
        lda     #$00
        rts
.endproc
