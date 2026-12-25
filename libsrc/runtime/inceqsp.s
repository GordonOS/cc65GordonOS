;
; GordonOS fork addition (see NOTICE).
;
; GordonOS runtime: add one to the 16-bit stack value at (c_sp),y (low byte)
; and (c_sp),y+1 (high byte) and return the new value in AX.
; inceq0sp is the offset-zero entry.  Both forward to addeqysp with X=0, A=1.
;

        .export         inceq0sp, inceqysp
        .import         addeqysp

inceq0sp:
        ldy     #$00
inceqysp:
        ldx     #$00
        lda     #$01
        jmp     addeqysp
