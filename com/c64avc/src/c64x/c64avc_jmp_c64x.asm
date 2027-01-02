; c64avc_jmp_c64x.asm: the decoder's own setjmp / longjmp (the DSP blob links no RTS beyond the compiler helpers).
; c64avc_dec.c uses them for one thing: leaving c64avc_dec_finish_mb_row (.text, SDRAM) when the yield hook reports
; the decoder's L2 code unusable, without returning into the slice loop that runs in that code.
;
; COFF ABI: the callee-saved registers A10..A15, B10..B13 and B15 (SP), plus return address B3.
; DP (B14) is never touched anywhere in the far-model blob (enforced by dis6x check), so slot +40 is left unused.
; env: 13 words, word aligned.
; Target: plain DM642 C64x (-mv6400), COFF ABI. Plain .text (SDRAM, never L2). 0 B14, 0 SPLOOP.

        .global _c64avc_setjmp
        .global _c64avc_longjmp

        .text

; =============================================================================
; int c64avc_setjmp(uint32_t env[13] [A4]): 0 (c64avc_longjmp(env, v) returns here again with v, 1 for 0)
; =============================================================================
_c64avc_setjmp:
          STW     .D1T1  A10, *+A4(0)
          STW     .D1T1  A11, *+A4(4)
          STW     .D1T1  A12, *+A4(8)
          STW     .D1T1  A13, *+A4(12)
          STW     .D1T1  A14, *+A4(16)
          STW     .D1T1  A15, *+A4(20)
          STW     .D1T2  B10, *+A4(24)
          STW     .D1T2  B11, *+A4(28)
          STW     .D1T2  B12, *+A4(32)
          STW     .D1T2  B13, *+A4(36)
          STW     .D1T2  B15, *+A4(44)
          STW     .D1T2  B3, *+A4(48)
          BNOP    .S2    B3, 4                 ; return: 4 empty delay slots, the 5th below
          ZERO    .L1    A4                    ; (delay slot 5) result 0

; =============================================================================
; void c64avc_longjmp(uint32_t env[13] [A4], int val [B4]): back to where c64avc_setjmp(env) was called, as if it
; returned val (1 if val is 0). The frames in between are dropped (the caller holds no resource in them).
; =============================================================================
_c64avc_longjmp:
          LDW     .D1T2  *+A4(48), B3          ; return address (lands 4 cycles later)
          LDW     .D1T1  *+A4(0), A10
          LDW     .D1T1  *+A4(4), A11
          LDW     .D1T1  *+A4(8), A12
          LDW     .D1T1  *+A4(12), A13
          LDW     .D1T1  *+A4(16), A14
          LDW     .D1T1  *+A4(20), A15
          LDW     .D1T2  *+A4(24), B10
          LDW     .D1T2  *+A4(28), B11
          LDW     .D1T2  *+A4(32), B12
          LDW     .D1T2  *+A4(36), B13
          LDW     .D1T2  *+A4(44), B15          ; SP last (lands before the branch below is taken)
          MV      .L2    B4, B0                ; val != 0?
          MVK     .S1    1, A4                 ; result 1 ...
   [ B0]  MV      .L1X   B4, A4                ; ... or val
          BNOP    .S2    B3, 5                 ; B3 landed long ago; B15 lands in the delay slots
