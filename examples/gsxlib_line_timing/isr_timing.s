;--------------------------------------------------------------------------
; gsxlib_line_timing - the interrupt handlers and the cycle-counted code.
;
; The IRQ vector (crt0_timing.s, 0x38) is `ex af,af' : exx : jp (hl)`: an
; interrupt goes to the handler HL' points to, 25 cycles after the Z80
; starts taking it (13 to take it, 12 at 0x38). The shadow registers
; belong to the interrupts - nothing else in this ROM touches them:
;
;   HL'  the next interrupt's handler
;   C'   0xBF, the VDP control port
;   DE'  the next slot's value (CYCLES and LINE IRQ)
;   B'   the slots left (CYCLES and LINE IRQ)
;   AF'  the handlers' scratch
;
; A frame's chain, armed in the VBlank (tt_vblank, register 10 = 3): the count
; runs out on line 3 and on line 7 (two dummies, which set the counts the
; next run-outs take - a count written is taken at the run-out after next),
; then on the run's first line, and - with register 10 = 0 - on every line
; after it for HALT and LINE IRQ.
;
; The run is TT_SLOTS slots, slot k the interrupt on line 38 + k (CYCLES:
; 228 cycles on from slot 0's): each writes register 8 with tt_table[k].
; Phases are counted the way GSXStrips counts its 301: cycles from the
; start of the interrupt's acceptance to the end of the OUT that sends
; register 8's second byte.
;--------------------------------------------------------------------------
        .module isr_timing

; register 0 as SMSlib leaves it (mode 4) with the first column hidden, and
; the line interrupt off or on: each run turns it off as it ends - so its end
; doesn't hang on whether the count it leaves is taken in time - and the
; VBlank on for the next
TT_REG0_OFF = 0x24
TT_REG0_ON  = 0x34

        .globl _SMS_isr
        .globl _VDPBlank
        .globl _tt_table, _tt_slots, _tt_c3, _tt_c4, _tt_runEntry, _tt_entryA, _tt_scratch
        .globl _tt_nextArmed, _tt_nextC3, _tt_nextC4, _tt_nextRun, _tt_nextEntryA

        .area _CODE

; VBlank, and anything else nothing is armed for: SMSlib's ISR, the
; registers as the interrupt found them
_tt_hNormal::
        exx                     ; 4
        ex af, af'              ; 4  '
        jp _SMS_isr             ; 10

; Dummy 1 (line 3): the count after dummy 2, to the run's first interrupt
_tt_hD1::                       ; 25
        in a, (c)               ; the interrupt taken off (status read)
        ld a, (_tt_c3)
        out (c), a
        ld a, #0x8A             ; register 10
        out (c), a
        ld hl, #_tt_hD2
        exx
        ex af, af'              ; '
        ei
        ret

; Dummy 2 (line 7): the count after the run's first interrupt - 0 for an
; interrupt every line, 255 for none - and the run's handler
_tt_hD2::
        in a, (c)
        ld a, (_tt_c4)
        out (c), a
        ld a, #0x8A
        out (c), a
        ld hl, (_tt_runEntry)   ; into its slide, for the phase
        exx
        ex af, af'              ; '
        ei
        ret

;--------------------------------------------------------------------------
; CYCLES: the run's interrupt writes every slot itself, one each 228
; cycles - a line - keeping the CPU throughout. Entered d NOPs into the
; slide: slot 0 is written 63 + 4d cycles in, slot k 228 k later.
;--------------------------------------------------------------------------
_tt_slideB::
        .rept 112
        nop
        .endm
_tt_hRunB::                     ; 25 + 4d
1$:     ld a, (de)              ; 7
        out (c), a              ; 12
        ld a, #0x88             ; 7   register 8
        out (c), a              ; 12  63 + 4d in, then every 228
        inc de                  ; 6
        ld a, #10               ; 7
2$:     dec a                   ; 4
        jr nz, 2$               ; 12 / 7: 162 with the ld
        ld a, r                 ; 9
        djnz 1$                 ; 13: 228 a slot
        in a, (c)               ; the run's interrupt taken off
        ld a, #TT_REG0_OFF      ; the line interrupt off till the VBlank
        out (c), a
        ld a, #0x80             ; register 0
        out (c), a
        ld hl, #_tt_hNormal
        exx
        ex af, af'              ; '
        ei
        ret

;--------------------------------------------------------------------------
; LINE IRQ: an interrupt every line (register 10 = 0), each writing its own
; slot, as short as it can be: 116 + 4d cycles. Entered d NOPs into the
; slide: written 63 + 4d cycles in.
;--------------------------------------------------------------------------
_tt_slideC::
        .rept 24
        nop
        .endm
_tt_hRunC::                     ; 25 + 4d
        ld a, (de)              ; 7
        out (c), a              ; 12
        ld a, #0x88             ; 7   register 8
        out (c), a              ; 12  63 + 4d in
        in a, (c)               ; 12  the interrupt taken off
        inc de                  ; 6
        djnz 1$                 ; 13
        ld a, #0xFF             ; the last slot: the count to 255, no more
        out (c), a              ; run-outs this frame...
        ld a, #0x8A
        out (c), a
        ld a, #TT_REG0_OFF      ; ...and the line interrupt off till the
        out (c), a              ; VBlank, for the one that may still come
        ld a, #0x80             ; register 0
        out (c), a
        ld hl, #_tt_hNormal
1$:     exx                     ; 4
        ex af, af'              ; 4  '
        ei                      ; 4
        ret                     ; 10: 116 + 4d an interrupt

;--------------------------------------------------------------------------
; HALT: the interrupt the line before the run's first slot stays, and
; sleeps through the others (register 10 = 0) with the interrupts on,
; writing a slot after each: as HALT is all the CPU runs when they come,
; each is taken 0-3 cycles after it is raised, the same on every line.
; Their handler only takes them off. Each slot is written 111 + 4d cycles
; after its interrupt is taken: 59 to come back from it, 4 + 4d + 10
; through the slide, and the write.
;--------------------------------------------------------------------------
_tt_hAck::                      ; 25
        in a, (c)               ; 12
        exx                     ; 4
        ex af, af'              ; 4  '
        ei                      ; 4
        ret                     ; 10: back 59 cycles in

_tt_hRunA::                     ; 25, the line before slot 0
        ld hl, #_tt_hAck        ; the run's interrupts: taken off, no more
        in a, (c)               ; this one taken off
        exx
        ex af, af'              ; '  the registers the interrupt found...
        push af
        push bc
        push de
        push hl                 ; ...kept for the way back
        ld de, #_tt_table
        ld a, (_tt_slots)
        ld b, a
        ld c, #0xBF
        ld hl, (_tt_entryA)     ; into the slide, for the phase
tt_loopA:
        ei                      ; 4
        halt                    ; the next line's interrupt; back 59 in
        jp (hl)                 ; 4   d NOPs, then back to the write
_tt_writeA::
        ld a, (de)              ; 7
        out (c), a              ; 12
        ld a, #0x88             ; 7   register 8
        out (c), a              ; 12  111 + 4d in
        inc de                  ; 6
        djnz tt_loopA           ; 13
        di                      ; the end: nothing to split the writes
        ld a, #0xFF             ; the count to 255, no more run-outs this
        out (c), a              ; frame...
        ld a, #0x8A
        out (c), a
        ld a, #TT_REG0_OFF      ; ...and the line interrupt off till the
        out (c), a              ; VBlank, for the one that may still come
        ld a, #0x80             ; register 0
        out (c), a
        exx
        ld hl, #_tt_hNormal
        exx
        pop hl
        pop de
        pop bc
        pop af
        ei
        ret

_tt_slideA::
        .rept 24
        nop
        .endm
        jp _tt_writeA           ; 10

;--------------------------------------------------------------------------
; void tt_vblank (void): SMSlib's frame interrupt hook. The frame's chain,
; armed from the VBlank itself - so that no frame goes without it, however
; long the main loop takes: the settings the main loop left (tt_next*)
; copied for this frame, the shadow registers set (dummy 1's handler, slot
; 0, the slots), register 10 written. Runs inside SMS_isr, which has read
; the status (the control port's pair starts over) and saved AF BC DE HL
; IY, with interrupts off.
;--------------------------------------------------------------------------
_tt_vblank::
        ld hl, (_tt_nextRun)
        ld (_tt_runEntry), hl
        ld hl, (_tt_nextEntryA)
        ld (_tt_entryA), hl
        ld a, (_tt_nextC3)
        ld (_tt_c3), a
        ld a, (_tt_nextC4)
        ld (_tt_c4), a
        ld a, (_tt_nextArmed)
        or a, a
        jr z, 1$
        ld a, (_tt_slots)
        exx
        ld hl, #_tt_hD1
        ld de, #_tt_table
        ld b, a
        ld c, #0xBF
        exx
        ld a, #3                ; the count runs out on line 3
        out (0xBF), a
        ld a, #0x8A             ; register 10
        out (0xBF), a
        ld a, #TT_REG0_ON       ; the line interrupt on: no flag is up, the
        out (0xBF), a           ; status was just read and the count has
        ld a, #0x80             ; been off since the run (register 0)
        out (0xBF), a
        ret
1$:     ld a, #255              ; nothing armed: the count off
        out (0xBF), a
        ld a, #0x8A
        out (0xBF), a
        ld a, #TT_REG0_OFF
        out (0xBF), a
        ld a, #0x80
        out (0xBF), a
        ret

;--------------------------------------------------------------------------
; unsigned int tt_busyFrame (void): the frame's load, from the VBlank's work
; to the next VBlank - long instructions, which an interrupt waits up to 22
; cycles for, 96 cycles a turn - and the turns it made (DE)
;--------------------------------------------------------------------------
_tt_busyFrame::
        push ix
        ld ix, #_tt_scratch
        ld de, #0
1$:     inc de                  ; 6
        inc 0 (ix)              ; 23
        ex (sp), hl             ; 19
        ex (sp), hl             ; 19
        ld a, (_VDPBlank)       ; 13
        or a, a                 ; 4
        jr z, 1$                ; 12: 96 a turn
        pop ix
        ret

; void tt_haltFrame (void): or asleep, so every interrupt is taken out of a
; HALT, 0-3 cycles after it is raised
_tt_haltFrame::
1$:     halt
        ld a, (_VDPBlank)
        or a, a
        jr z, 1$
        ret

; void tt_frameStart (void): nothing - a frame's mark for headless checks
; (here, where the compiler can't see it is empty and drop the call)
_tt_frameStart::
        ret
