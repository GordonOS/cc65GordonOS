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
        ldy     #$02
@L0:    asl     ptr1
        rol     a
        bcs     @S1
        cmp     ptr4
        bcc     @Q1
@S1:    sbc     ptr4
        inc     ptr1
@Q1:    asl     ptr1
        rol     a
        bcs     @S2
        cmp     ptr4
        bcc     @Q2
@S2:    sbc     ptr4
        inc     ptr1
@Q2:    asl     ptr1
        rol     a
        bcs     @S3
        cmp     ptr4
        bcc     @Q3
@S3:    sbc     ptr4
        inc     ptr1
@Q3:    asl     ptr1
        rol     a
        bcs     @S4
        cmp     ptr4
        bcc     @Q4
@S4:    sbc     ptr4
        inc     ptr1
@Q4:    dey
        bne     @L0
        rts
.endproc
