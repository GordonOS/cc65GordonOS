;
; Ullrich von Bassewitz, 2009-08-17
;
; CC65 runtime: multiplication for ints. Short versions.
;

        .export         tosumula0, tosmula0
        .export         mul8x16, mul8x16a
        .import         popptr1
        .importzp       ptr1, ptr4


;---------------------------------------------------------------------------
; 8x16 routine with external entry points used by the 16x16 routine in mul.s

tosmula0:
tosumula0:
        sta     ptr4
mul8x16:jsr     popptr1         ; Get left operand (Y=0 by popptr1)

        tya                     ; Clear byte 1
        ldy     #$02            ; Four groups of two bits
        ldx     ptr1+1          ; check if lhs is 8 bit only
        beq     mul8x8          ; Do 8x8 multiplication if high byte zero
mul8x16a:
        sta     ptr4+1          ; Clear byte 2

        lsr     ptr4            ; Get first bit into carry
@L0:        bcc     @S0

        clc
        adc     ptr1
        tax
        lda     ptr1+1          ; hi byte of left op
        adc     ptr4+1
        sta     ptr4+1
        txa

@S0:   ror     ptr4+1
        ror     a
        ror     ptr4
        bcc     @S1

        clc
        adc     ptr1
        tax
        lda     ptr1+1          ; hi byte of left op
        adc     ptr4+1
        sta     ptr4+1
        txa

@S1:   ror     ptr4+1
        ror     a
        ror     ptr4
        bcc     @S2

        clc
        adc     ptr1
        tax
        lda     ptr1+1          ; hi byte of left op
        adc     ptr4+1
        sta     ptr4+1
        txa

@S2:   ror     ptr4+1
        ror     a
        ror     ptr4
        bcc     @S3

        clc
        adc     ptr1
        tax
        lda     ptr1+1          ; hi byte of left op
        adc     ptr4+1
        sta     ptr4+1
        txa

@S3:   ror     ptr4+1
        ror     a
        ror     ptr4
        dey
        bne     @L0
        tax
        lda     ptr4            ; Load the result
        rts

;---------------------------------------------------------------------------
; 8x8 multiplication routine

mul8x8:
        ldy     #$02            ; Four groups of two bits
        lsr     ptr4            ; Get first bit into carry
@L0:        bcc     @S0
        clc
        adc     ptr1
@S0:   ror
        ror     ptr4
        bcc     @S1
        clc
        adc     ptr1
@S1:   ror
        ror     ptr4
        bcc     @S2
        clc
        adc     ptr1
@S2:   ror
        ror     ptr4
        bcc     @S3
        clc
        adc     ptr1
@S3:   ror
        ror     ptr4
        dey
        bne     @L0
        tax
        lda     ptr4            ; Load the result
        rts                     ; Done

