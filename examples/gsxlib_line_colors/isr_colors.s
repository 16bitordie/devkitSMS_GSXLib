;--------------------------------------------------------------------------
; gsxlib_line_colors - the interrupt handlers.
;
; The IRQ vector (crt0_colors.s, 0x38) is `ex af,af' : exx : jp (hl)`, as
; gsxlib_line_timing's: an interrupt goes to the handler HL' points to, 25
; cycles after the Z80 starts taking it. The shadow registers belong to the
; interrupts: HL' the next one's handler, C' 0xBF, the VDP control port.
;
; A frame's chain, armed in the VBlank (lc_vblank, register 10 = 3): the
; count runs out on line 3 and on line 7 (two dummies, which set the counts
; the next run-outs take - a count written is taken at the run-out after
; next), then on the run's line. The run is code main.c writes in RAM
; (lc_code), counted to the cycle, and starts one of two ways:
;
;   hSync    two lines before the cut: it gets everything ready, then sleeps
;            in HALT till the next line's interrupt, so its writes come at the
;            same cycle whatever the main loop was doing
;   hDirect  the line before the cut: no wait, but its writes come up to ~22
;            cycles late, what the main loop's instruction had left
;
; Phases are counted as gsxlib_line_timing counts them: cycles from the start
; of the acceptance of the interrupt on the line before the cut to the end of
; the OUT.
;--------------------------------------------------------------------------
        .module isr_colors

; register 0 as SMSlib leaves it (mode 4) with the first column hidden, and
; the line interrupt off or on
LC_REG0_OFF = 0x24
LC_REG0_ON  = 0x34

        .globl _SMS_isr
        .globl _VDPBlank
        .globl _lc_code, _lc_c3, _lc_c4, _lc_run, _lc_scratch, _lc_setA
        .globl _lc_nextArmed, _lc_nextC3, _lc_nextC4, _lc_nextRun, _lc_paint

        .area _CODE

; VBlank, and anything else nothing is armed for: SMSlib's ISR, the
; registers as the interrupt found them
_lc_hNormal::
        exx
        ex af, af'              ; '
        jp _SMS_isr

; Dummy 1 (line 3): the count after dummy 2, to the run's interrupt
_lc_hD1::
        in a, (c)               ; the interrupt taken off (status read)
        ld a, (_lc_c3)
        out (c), a
        ld a, #0x8A             ; register 10
        out (c), a
        ld hl, #_lc_hD2
        exx
        ex af, af'              ; '
        ei
        ret

; Dummy 2 (line 7): the count after the run's interrupt - 0 for one more on
; the next line, 255 for none - and the run's handler
_lc_hD2::
        in a, (c)
        ld a, (_lc_c4)
        out (c), a
        ld a, #0x8A
        out (c), a
        ld hl, (_lc_run)
        exx
        ex af, af'              ; '
        ei
        ret

; The interrupt hSync sleeps for: taken off, and back 59 cycles in
_lc_hAck::                      ; 25
        in a, (c)               ; 12
        exx                     ; 4
        ex af, af'              ; 4  '
        ei                      ; 4
        ret                     ; 10

; Two lines before the cut. lc_code runs on the main registers, kept here
_lc_hSync::
        ld hl, #_lc_hAck
        in a, (c)
        exx
        ex af, af'              ; '
        push af
        push bc
        push de
        push hl
        jp _lc_code             ; ...ei : halt, back 59 in, di...
_lc_endSync::
        call lc_lineIrqOff
        exx
        ld hl, #_lc_hNormal
        exx
        pop hl
        pop de
        pop bc
        pop af
        ei
        ret

; The line before the cut. lc_code runs on the shadow registers, from cycle 47
_lc_hDirect::                   ; 25
        in a, (c)               ; 12
        jp _lc_code             ; 10
_lc_endDirect::
        call lc_lineIrqOff
        ld hl, #_lc_hNormal
        ld c, #0xBF
        exx
        ex af, af'              ; '
        ei
        ret

; No more run-outs this frame, and the line interrupt off till the VBlank
; for the one that may still come
lc_lineIrqOff:
        ld a, #0xFF
        out (0xBF), a
        ld a, #0x8A
        out (0xBF), a
        ld a, #LC_REG0_OFF
        out (0xBF), a
        ld a, #0x80
        out (0xBF), a
        ret

;--------------------------------------------------------------------------
; void lc_vblank (void): SMSlib's frame interrupt hook. The frame's chain
; armed with the settings the main loop left (lc_next*), and the colours the
; cut changed put back: both palettes' set A - when lc_paint asks for it, which
; an armed frame does for the next. Otherwise the VDP's address stays as the
; main loop has it, which may be drawing.
;--------------------------------------------------------------------------
_lc_vblank::
        ld hl, (_lc_nextRun)
        ld (_lc_run), hl
        ld a, (_lc_nextC3)
        ld (_lc_c3), a
        ld a, (_lc_nextC4)
        ld (_lc_c4), a
        ld a, (_lc_nextArmed)
        or a, a
        jr z, 1$
        exx
        ld hl, #_lc_hD1
        ld c, #0xBF
        exx
        ld a, #3                ; the count runs out on line 3
        out (0xBF), a
        ld a, #0x8A
        out (0xBF), a
        ld a, #LC_REG0_ON
        out (0xBF), a
        ld a, #0x80
        out (0xBF), a
        call 2$
        ld a, #1                ; the run is about to change them
        ld (_lc_paint), a
        ret
1$:     ld a, (_lc_paint)
        or a, a
        ret z
        call lc_lineIrqOff
2$:     xor a, a                ; the whole CRAM, from entry 0
        ld (_lc_paint), a
        out (0xBF), a
        ld a, #0xC0
        out (0xBF), a
        ld hl, #_lc_setA
        ld bc, #0x20BE
        otir
        ret

;--------------------------------------------------------------------------
; void lc_busyFrame (void): the main loop's load, to the next VBlank: long
; instructions, which an interrupt waits up to 22 cycles for, as in a game
;--------------------------------------------------------------------------
_lc_busyFrame::
        push ix
        ld ix, #_lc_scratch
1$:     inc 0 (ix)              ; 23
        ex (sp), hl             ; 19
        ex (sp), hl             ; 19
        ld a, (_VDPBlank)       ; 13
        or a, a
        jr z, 1$
        pop ix
        ret

; void lc_frameStart (void): nothing - a frame's mark for headless checks
_lc_frameStart::
        ret
