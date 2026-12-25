;
; GordonOS fork addition (see NOTICE).
;
; GordonOS runtime: zero the two bytes at (c_sp),0..1.
; Leaves A = 0, Y = 1, X unchanged and the N/Z flags as `iny` leaves them
; (Z clear, N clear); carry is unchanged.  Replaces the common inline
; ldy #0; tya; sta (c_sp),y; iny; sta (c_sp),y sequence.
;

        .export         zero2sp
        .importzp       c_sp

.proc   zero2sp

        ldy     #$00
        tya
        sta     (c_sp),y
        iny
        sta     (c_sp),y
        rts

.endproc
