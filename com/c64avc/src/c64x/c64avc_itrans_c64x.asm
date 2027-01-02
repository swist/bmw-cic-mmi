; c64avc_itrans_c64x.asm: Hand-scheduled C64x assembly for H.264 inverse quantization & transforms.
; Target: DM642 plain C64x (-mv6400), COFF ABI, far data/const. 0 B14, 0 SPLOOP.
; All hot functions sit in .sect ".c64avc_hot:_<name>" (L2RGN).

        .global _c64avc_dequant_4x4
        .global _c64avc_dequant_8x8
        .global _c64avc_flat_scale_4x4
        .global _c64avc_flat_scale_8x8
        .global _c64avc_itrans_nonflat_4x4_add
        .global _c64avc_itrans_nonflat_8x8_add

; ============================================================================
; void c64avc_idct_dc_2x2(int16_t dc[4], int qp, const uint8_t *scale_list)
;   A4=dc, B4=qp, A6=scale_list, B3=ret. Leaf, 0 stack.
; Internal entry _inter_dc2x2_flat(A4=dc, B4=qp; B3=ret) -> A4=(dc1:dc0), A5=(dc3:dc2),
;   skips memory stores (A2=0, A6=0), preserves A10..A15, B10..B15!
; ============================================================================
        .sect   ".c64avc_hot:_c64avc_idct_dc_2x2"
        .global _c64avc_idct_dc_2x2
_c64avc_idct_dc_2x2:
          MVK     .L1    1, A2                      ; store STH to dc[0..3]

_dc2x2_body:
          MV      .D2X   A4, B5                     ; c1
||        LDH     .D1T1  *+A4[0], A20               ; c1
||        MV      .L1    A6, A0                     ; c1
||        ZERO    .L2    B16                        ; c1
||        MVK     .S2    51, B17                    ; c1

          LDH     .D2T2  *+B5[1], B20               ; c2
||        LDH     .D1T1  *+A4[2], A21               ; c2
|| [!A0]  MVK     .S1    16, A18                    ; c2
||        MAX2    .L2    B4, B16, B4                ; c2
||        MVK     .S2    43, B18                    ; c2

          LDH     .D2T2  *+B5[3], B21               ; c3
|| [A0]   LDBU    .D1T1  *A6, A18                   ; c3
||        MIN2    .L2    B4, B17, B4                ; c3
||        MVKL    .S2    _c64avc_dequant_4x4, B9    ; c3

          MPY     .M2    B4, B18, B19               ; c4
||        MVKH    .S2    _c64avc_dequant_4x4, B9    ; c4

          NOP                                   ; c5

          SHRU    .S2    B19, 8, B6                 ; c6

          MPY     .M2    6, B6, B7                  ; c7
||        ADD     .L1X   A20, B20, A22              ; c7
||        MV      .L2X   A21, B30                   ; c7

          SUB     .L1X   A20, B20, A23              ; c8
||        ADD     .L2X   B21, A21, B22              ; c8
||        SUB     .S2    B30, B21, B23              ; c8

          SUB     .L2    B4, B7, B8                 ; c9
||        ADD     .L1X   A22, B22, A24              ; c9
||        MV      .S2X   A22, B31                   ; c9

          SHL     .S2    B8, 4, B8                  ; c10
||        ADD     .L1X   A23, B23, A25              ; c10
||        SUB     .D2    B31, B22, B24              ; c10
||        MV      .L2X   A23, B30                   ; c10

          LDBU    .D2T2  *+B9[B8], B18              ; c11
||        SUB     .L2    B30, B23, B25              ; c11

          CMPLT   .L2    4, B6, B1                  ; c12

   [B1]   ADD     .L2    -5, B6, B16                ; c13
|| [!B1]  SUB     .S2    5, B6, B16                 ; c13

          MV      .L1X   B16, A16                   ; c14

          NOP                                   ; c15

          MPY     .M1X   A18, B18, A19              ; c16

          NOP                                   ; c17

          MV      .L2X   A19, B19                   ; c18
||        MPYLI   .M1    A19, A24, A7:A6            ; c18

          MPYLI   .M2    B19, B24, B27:B26          ; c19
||        MPYLI   .M1    A19, A25, A9:A8            ; c19

          MPYLI   .M2    B19, B25, B29:B28          ; c20

          NOP                                   ; c21

   [B1]   SHL     .S1    A6, A16, A6                ; c22

   [!B1]  SHR     .S1    A6, A16, A6                ; c23
|| [B1]   SHL     .S2    B26, B16, B26              ; c23

   [B1]   SHL     .S1    A8, A16, A8                ; c24
|| [A2]   STH     .D1T1  A6, *+A4[0]                ; c24
||        B       .S2    B3                         ; c24

   [!B1]  SHR     .S1    A8, A16, A8                ; c25
|| [!B1]  SHR     .S2    B26, B16, B26              ; c25

   [B1]   SHL     .S2    B28, B16, B28              ; c26
|| [A2]   STH     .D1T1  A8, *+A4[1]                ; c26
|| [A2]   STH     .D2T2  B26, *+B5[2]               ; c26
|| [!A2]  PACK2   .L1    A8, A6, A4                 ; c26

   [!B1]  SHR     .S2    B28, B16, B28              ; c27

   [A2]   STH     .D2T2  B28, *+B5[3]               ; c28
|| [!A2]  PACK2   .L2    B28, B26, B4               ; c28

   [!A2]  MV      .L1X   B4, A5                     ; c29



; ============================================================================
; void c64avc_iq_idct_4x4_add(uint8_t *dst, uint32_t stride,
;                             const int16_t coeff[16], int qp,
;                             const uint8_t *scale_list, int has_dc, int16_t dc_val)
; ============================================================================
        .sect   ".c64avc_hot:_c64avc_iq_idct_4x4_add"
        .global _c64avc_iq_idct_4x4_add
_c64avc_iq_idct_4x4_add:
          MV      .L1    A6, A0
||        MV      .D1    A8, A1
||        MV      .L2    B8, B0
||        MVKL    .S2    _c64avc_flat_scale_4x4, B16

   [!A0]  B       .S1    _iq4_no_coeff
||        MVKH    .S2    _c64avc_flat_scale_4x4, B16
|| [!A0]  ZERO    .L1    A1

          CMPEQ   .L2X   A8, B16, B1
||        MVKL    .S2    _c64avc_itrans_nonflat_4x4_add, B17

   [B1]   ZERO    .L1    A1
||        MVKH    .S2    _c64avc_itrans_nonflat_4x4_add, B17

          NOP     2

   [A1]   B       .S2    B17
   [!A1]  B       .S1    _itrans_4x4_qp_setup
          NOP     4
          MV      .L1X   B6, A8
||        MV      .L2X   A6, B6
||        MV      .D1    A10, A9
||        ADDKPC  .S2    _iq4_got_qp, B2, 0

_iq4_got_qp:
          B       .S1    _itrans_4x4_idct_core
          ADDKPC  .S2    _iq4_luma_clipadd, B2, 4

_iq4_luma_clipadd:
          LDW     .D1T1  *A4, A28                   ; c1
||        ADD     .L2X   B4, A4, B5                 ; c1
||        SHL     .S2    B4, 1, B19                 ; c1

          ADD     .L1X   A4, B19, A5                ; c2
||        ADD     .L2    B5, B19, B8                ; c2
||        LDW     .D2T2  *B5, B28                   ; c2

          LDW     .D1T1  *A5, A29                   ; c3
||        LDW     .D2T2  *B8, B29                   ; c3

          NOP                                   ; c4

          NOP                                   ; c5

          UNPKLU4 .L1    A28, A24                   ; c6

          UNPKHU4 .L1    A28, A25                   ; c7
||        ADD2    .S1    A24, A20, A24              ; c7
||        UNPKLU4 .L2    B28, B24                   ; c7

          ADD2    .S1X   A25, B20, A25              ; c8
||        UNPKHU4 .L2    B28, B25                   ; c8
||        ADD2    .D2X   B24, A21, B24              ; c8
||        UNPKLU4 .L1    A29, A26                   ; c8
||        B       .S2    B3                         ; c8

          ADD2    .S2    B25, B21, B25              ; c9
||        UNPKHU4 .L1    A29, A27                   ; c9
||        ADD2    .S1    A26, A22, A26              ; c9
||        UNPKLU4 .L2    B29, B26                   ; c9

          SPACKU4 .S1    A25, A24, A28              ; c10
||        ADD2    .L1X   A27, B22, A27              ; c10
||        UNPKHU4 .L2    B29, B27                   ; c10
||        ADD2    .S2X   B26, A23, B26              ; c10

          STW     .D1T1  A28, *A4                   ; c11
||        SPACKU4 .S2    B25, B24, B28              ; c11
||        SPACKU4 .S1    A27, A26, A29              ; c11
||        ADD2    .L2    B27, B23, B27              ; c11

          STW     .D2T2  B28, *B5                   ; c12
||        STW     .D1T1  A29, *A5                   ; c12
||        SPACKU4 .S2    B27, B26, B29              ; c12

          STW     .D2T2  B29, *B8                   ; c13



_iq4_no_coeff:
   [!B0]  B       .S2    B3
||        MVK     .S1    32, A16
          ADD     .L1    A10, A16, A16
          SHR     .S1    A16, 6, A16
          MV      .L1    A16, A0
          NOP     2
   [!A0]  B       .S2    B3

   [ A0]  LDW     .D1T1  *A4, A20                   ; c1
||        ADD     .L2X   B4, A4, B5                 ; c1
||        SHL     .S2    B4, 1, B7                  ; c1
||        PACK2   .L1    A16, A16, A16              ; c1

          ADD     .L1X   A4, B7, A5                 ; c2
||        ADD     .L2    B5, B7, B8                 ; c2
||        MV      .S2X   A16, B16                   ; c2
|| [ A0]  LDW     .D2T2  *B5, B20                   ; c2

   [ A0]  LDW     .D1T1  *A5, A21                   ; c3
|| [ A0]  LDW     .D2T2  *B8, B21                   ; c3

          NOP                                   ; c4

          NOP                                   ; c5

          UNPKLU4 .L1    A20, A22                   ; c6

          UNPKHU4 .L1    A20, A23                   ; c7
||        ADD2    .S1    A22, A16, A22              ; c7
||        UNPKLU4 .L2    B20, B22                   ; c7

          ADD2    .S1    A23, A16, A23              ; c8
||        UNPKHU4 .L2    B20, B23                   ; c8
||        ADD2    .D2    B22, B16, B22              ; c8
||        UNPKLU4 .L1    A21, A24                   ; c8
||        B       .S2    B3                         ; c8

          ADD2    .S2    B23, B16, B23              ; c9
||        UNPKHU4 .L1    A21, A25                   ; c9
||        ADD2    .S1    A24, A16, A24              ; c9
||        UNPKLU4 .L2    B21, B24                   ; c9

          SPACKU4 .S1    A23, A22, A20              ; c10
||        ADD2    .L1    A25, A16, A25              ; c10
||        UNPKHU4 .L2    B21, B25                   ; c10
||        ADD2    .S2    B24, B16, B24              ; c10

          STW     .D1T1  A20, *A4                   ; c11
||        SPACKU4 .S2    B23, B22, B20              ; c11
||        SPACKU4 .S1    A25, A24, A21              ; c11
||        ADD2    .L2    B25, B16, B25              ; c11

          STW     .D2T2  B20, *B5                   ; c12
||        STW     .D1T1  A21, *A5                   ; c12
||        SPACKU4 .S2    B25, B24, B21              ; c12

          STW     .D2T2  B21, *B8                   ; c13



_itrans_4x4_qp_setup:
; ---- QP set-up (shared with the luma 4x4 and inter MB paths): 22 cycles, no cross-path stall ----
          ZERO    .L1    A16                        ; c1
||        MVK     .S1    51,A17                     ; c1

          MAX2    .L1    A8,A16,A22                 ; c2
||        MVK     .S1    43,A18                     ; c2

          MIN2    .L1    A22,A17,A22                ; c3
||        MVKL    .S1    _c64avc_dequant_4x4,A16    ; c3

          MPY     .M1    A22,A18,A19                ; c4
||        MVKH    .S1    _c64avc_dequant_4x4,A16    ; c4

          NOP                                   ; c5

          SHRU    .S1    A19,8,A7                   ; c6

          MPY     .M1    6,A7,A20                   ; c7

          MV      .L2X   A7,B7                      ; c8

          SUB     .L1    A22,A20,A21                ; c9

          SHL     .S1    A21,4,A21                  ; c10

          ADD     .L1    A16,A21,A16                ; c11

          NOP                                   ; c12

          MV      .L2X   A16,B18                    ; c13
||        LDW     .D1T1  *+A16[0],A16               ; c13

          LDW     .D2T2  *+B18[1],B17               ; c14

          NOP                                   ; c15

          NOP                                   ; c16

          B       .S2    B2                         ; c17

          UNPKLU4 .L1    A16,A16                    ; c18

          UNPKLU4 .L2    B17,B17                    ; c19
||        SHL     .S1    A16,A7,A16                 ; c19

          SHL     .S2    B17,B7,B17                 ; c20

          MV      .L2X   A16,B16                    ; c21

          MV      .L1X   B17,A17                    ; c22

_itrans_4x4_idct_core:
; ---- 4x4 dequant + transform core (also the luma 4x4 path): 31 cycles, no cross-path stall ----
          MV      .L1X   B6,A6                      ; c1
||        LDW     .D2T2  *+B6[4],B20                ; c1
||        MVKL    .S1    0x0020,A30                 ; c1

          LDW     .D1T1  *+A6[0],A20                ; c2
||        LDW     .D2T2  *+B6[5],B21                ; c2
||        MVKH    .S1    0x00200000,A30             ; c2

          LDW     .D1T1  *+A6[1],A21                ; c3
||        LDW     .D2T2  *+B6[6],B22                ; c3

          LDW     .D1T1  *+A6[2],A22                ; c4
||        LDW     .D2T2  *+B6[7],B23                ; c4

          LDW     .D1T1  *+A6[3],A23                ; c5

          MPY2    .M2    B20,B16,B25:B24            ; c6

          MPY2    .M1    A20,A16,A25:A24            ; c7
||        MPY2    .M2    B21,B16,B27:B26            ; c7

          MPY2    .M1    A21,A16,A27:A26            ; c8
||        MPY2    .M2    B22,B17,B19:B18            ; c8

          MPY2    .M1    A22,A17,A19:A18            ; c9
||        MPY2    .M2    B23,B17,B31:B30            ; c9

          MPY2    .M1    A23,A17,A7:A6              ; c10
||        PACK2   .L2    B25,B24,B20                ; c10

          PACK2   .L1    A25,A24,A20                ; c11
||        PACK2   .L2    B27,B26,B21                ; c11

          PACK2   .L1    A27,A26,A21                ; c12
||        PACK2   .L2    B19,B18,B22                ; c12
|| [B0]   PACKHL2 .S1    A20,A9,A20                 ; c12

          PACK2   .L1    A19,A18,A22                ; c13
||        PACK2   .L2    B31,B30,B23                ; c13
||        PACKH2  .S2    B22,B20,B25                ; c13

          PACK2   .L1    A7,A6,A23                  ; c14
||        PACKH2  .S1    A22,A20,A25                ; c14
||        PACK2   .S2    B22,B20,B24                ; c14
||        PACKH2  .L2    B23,B21,B27                ; c14

          PACK2   .S1    A22,A20,A24                ; c15
||        PACKH2  .L1    A23,A21,A27                ; c15
||        PACK2   .L2    B23,B21,B26                ; c15
||        SHR2    .S2    B25,1,B6                   ; c15

          PACK2   .L1    A23,A21,A26                ; c16
||        SHR2    .S1    A25,1,A6                   ; c16
||        ADD2    .L2    B24,B26,B18                ; c16
||        SUB2    .D2    B24,B26,B19                ; c16
||        SHR2    .S2    B27,1,B7                   ; c16

          ADD2    .L1    A24,A26,A18                ; c17
||        SUB2    .D1    A24,A26,A19                ; c17
||        SHR2    .S1    A27,1,A7                   ; c17
||        SUB2    .L2    B6,B27,B6                  ; c17
||        ADD2    .S2    B25,B7,B7                  ; c17

          SUB2    .L1    A6,A27,A6                  ; c18
||        ADD2    .S1    A25,A7,A7                  ; c18
||        ADD2    .L2    B18,B7,B20                 ; c18
||        ADD2    .S2    B19,B6,B21                 ; c18
||        SUB2    .D2    B19,B6,B22                 ; c18

          ADD2    .D1    A18,A7,A20                 ; c19
||        SUB2    .L1    A19,A6,A22                 ; c19
||        SUB2    .S1    A18,A7,A23                 ; c19
||        SUB2    .L2    B18,B7,B23                 ; c19
||        PACK2   .S2    B21,B20,B18                ; c19

          ADD2    .L1    A19,A6,A21                 ; c20
||        MVKL    .S2    0x0020,B30                 ; c20
||        PACKH2  .L2    B21,B20,B19                ; c20
||        PACK2   .S1    A23,A22,A18                ; c20

          MV      .S1X   B18,A26                    ; c21
||        PACKH2  .L1    A23,A22,A19                ; c21
||        PACK2   .L2    B23,B22,B26                ; c21
||        PACKH2  .S2    B23,B22,B27                ; c21

          PACK2   .L1    A21,A20,A24                ; c22
||        MV      .S1X   B19,A27                    ; c22
||        MV      .L2X   A18,B24                    ; c22
||        MVKH    .S2    0x00200000,B30             ; c22

          PACKH2  .L1    A21,A20,A25                ; c23
||        MV      .L2X   A19,B25                    ; c23
||        ADD2    .S1    A24,A26,A18                ; c23
||        SUB2    .D1    A24,A26,A19                ; c23
||        ADD2    .S2    B24,B26,B18                ; c23
||        SUB2    .D2    B24,B26,B19                ; c23

          ADD2    .L1    A18,A30,A18                ; c24
||        ADD2    .D1    A19,A30,A19                ; c24
||        SHR2    .S1    A25,1,A6                   ; c24
||        ADD2    .L2    B18,B30,B18                ; c24
||        SHR2    .S2    B25,1,B6                   ; c24
||        ADD2    .D2    B19,B30,B19                ; c24

          SHR2    .S1    A27,1,A7                   ; c25
||        SUB2    .L1    A6,A27,A6                  ; c25
||        SHR2    .S2    B27,1,B7                   ; c25
||        SUB2    .L2    B6,B27,B6                  ; c25

          ADD2    .L1    A25,A7,A7                  ; c26
||        ADD2    .S1    A19,A6,A21                 ; c26
||        SUB2    .D1    A19,A6,A22                 ; c26
||        ADD2    .L2    B25,B7,B7                  ; c26
||        ADD2    .D2    B19,B6,B21                 ; c26
||        B       .S2    B2                         ; c26

          ADD2    .L1    A18,A7,A20                 ; c27
||        SUB2    .S1    A18,A7,A23                 ; c27
||        ADD2    .L2    B18,B7,B20                 ; c27
||        SUB2    .S2    B19,B6,B22                 ; c27
||        SUB2    .D2    B18,B7,B23                 ; c27

          SHR2    .S1    A20,6,A20                  ; c28
||        SHR2    .S2    B20,6,B20                  ; c28

          SHR2    .S1    A21,6,A21                  ; c29
||        SHR2    .S2    B21,6,B21                  ; c29

          SHR2    .S1    A22,6,A22                  ; c30
||        SHR2    .S2    B22,6,B22                  ; c30

          SHR2    .S1    A23,6,A23                  ; c31
||        SHR2    .S2    B23,6,B23                  ; c31

; ============================================================================
; void c64avc_iq_idct_8x8_add(uint8_t *dst, uint32_t stride,
;                             const int16_t coeff[64], int qp,
;                             const uint8_t *scale_list)
; ============================================================================
        .sect   ".c64avc_hot:_c64avc_iq_idct_8x8_add"
        .global _c64avc_iq_idct_8x8_add
_c64avc_iq_idct_8x8_add:
          MV      .L1    A6, A0
||        MV      .D1    A8, A1
||        MVKL    .S1    _c64avc_flat_scale_8x8, A16

   [!A0]  B       .S2    B3
||        MVKH    .S1    _c64avc_flat_scale_8x8, A16
|| [!A0]  ZERO    .L1    A1

          CMPEQ   .L1    A8, A16, A2
||        MVKL    .S2    _c64avc_itrans_nonflat_8x8_add, B17

   [A2]   ZERO    .L1    A1
||        MVKH    .S2    _c64avc_itrans_nonflat_8x8_add, B17

          ADDKPC  .S2    _itrans_8x8_flat_core, B2, 1

   [A1]   B       .S2    B17

_itrans_8x8_qp_setup:
          ZERO    .L2    B16                        ; c1
||        MVK     .S2    51, B17                    ; c1

          MAX2    .L2    B6, B16, B22               ; c2
||        MVK     .S2    43, B18                    ; c2

          MIN2    .L2    B22, B17, B22              ; c3
||        MVKL    .S2    _c64avc_dequant_8x8, B21   ; c3

          MPY     .M2    B22, B18, B19              ; c4
||        MVKH    .S2    _c64avc_dequant_8x8, B21   ; c4

          NOP                                   ; c5

          SHRU    .S2    B19, 8, B7                 ; c6

          MPY     .M2    6, B7, B20                 ; c7
||        ADD     .L2    -2, B7, B23                ; c7
||        SUB     .S2    2, B7, B7                  ; c7

          MAX2    .L2    B23, B16, B23              ; c8

          SUB     .L2    B22, B20, B9               ; c9
||        MV      .L1X   B23, A23                   ; c9

          SHL     .S2    B9, 6, B9                  ; c10
||        MAX2    .L2    B7, B16, B7                ; c10

          ADD     .L2    B21, B9, B21               ; c11
||        MV      .L1X   B7, A7                     ; c11

          MV      .L1X   B21, A21                   ; c12
||        LDW     .D2T2  *+B21[2], B20              ; c12

          LDW     .D1T1  *+A21[0], A20              ; c13

          LDW     .D1T1  *+A21[4], A22              ; c14

          NOP                                   ; c15

          NOP                                   ; c16

          UNPKLU4 .L2    B20, B16                   ; c17
||        B       .S2    B2                         ; c17

          UNPKLU4 .L1    A20, A16                   ; c18
||        UNPKHU4 .L2    B20, B17                   ; c18
||        SHL     .S2    B16, B23, B16              ; c18

          UNPKHU4 .L1    A20, A17                   ; c19
||        SHL     .S1    A16, A23, A16              ; c19
||        SHL     .S2    B17, B23, B17              ; c19

          UNPKLU4 .L1    A22, A18                   ; c20
||        SHL     .S1    A17, A23, A17              ; c20

          UNPKHU4 .L1    A22, A19                   ; c21
||        SHL     .S1    A18, A23, A18              ; c21

          SHL     .S1    A19, A23, A19              ; c22



_itrans_8x8_flat_core:
          ADDK    .S2    -136, B15
||        MV      .L2X   A6, B6
          ADD     .D2    B15, 8, B5
||        ADDK    .S2    16, B6
||        MVK     .S1    2, A0
          MV      .L1X   B5, A5
||        ADDK    .S2    16, B5
||        MV      .L2X   A0, B0

_iq8_p1:
; ---- pass 1 (rows: dequant, rounding, transform): 40 cycles per iteration, no cross-path stall ----
          LDW     .D1T1  *+A6[0],A20                ; c1
||        MV      .L1    A16,A8                     ; c1
||        MV      .S1    A17,A9                     ; c1
||        LDW     .D2T2  *+B6[1],B21                ; c1

          LDW     .D1T1  *+A6[1],A21                ; c2
||        LDW     .D2T2  *+B6[3],B23                ; c2

          LDW     .D2T2  *+B6[0],B20                ; c3
||        LDW     .D1T1  *+A6[2],A22                ; c3

          LDW     .D2T2  *+B6[2],B22                ; c4
||        LDW     .D1T1  *+A6[3],A23                ; c4
||        ADDK    .S1    32,A6                      ; c4
||        ADDK    .S2    32,B6                      ; c4

          NOP                                   ; c5

          MPY2    .M1    A20,A16,A25:A24            ; c6
||        MPY2    .M2    B21,B17,B27:B26            ; c6

          MPY2    .M1    A21,A17,A27:A26            ; c7
||        MPY2    .M2    B23,B17,B31:B30            ; c7

          MPY2    .M2    B20,B16,B25:B24            ; c8
||        MPY2    .M1    A22,A16,A29:A28            ; c8
||        MV      .L1    A18,A16                    ; c8
||        MV      .S1    A8,A18                     ; c8

          MPY2    .M2    B22,B16,B29:B28            ; c9
||        MPY2    .M1    A23,A17,A31:A30            ; c9
||        MV      .L1    A19,A17                    ; c9
||        MV      .S1    A9,A19                     ; c9

          ADD     .L1    A24,A7,A24                 ; c10
||        ADD     .S1    A25,A7,A25                 ; c10
||        ADD     .L2    B26,B7,B26                 ; c10
||        ADD     .S2    B27,B7,B27                 ; c10

          ADD     .L1    A26,A7,A26                 ; c11
||        ADD     .S1    A27,A7,A27                 ; c11
||        ADD     .L2    B30,B7,B30                 ; c11
||        ADD     .S2    B31,B7,B31                 ; c11

          ADD     .L2    B24,B7,B24                 ; c12
||        ADD     .S2    B25,B7,B25                 ; c12
||        ADD     .L1    A28,A7,A28                 ; c12
||        ADD     .S1    A29,A7,A29                 ; c12

          ADD     .L2    B28,B7,B28                 ; c13
||        ADD     .S2    B29,B7,B29                 ; c13
||        ADD     .L1    A30,A7,A30                 ; c13
||        ADD     .S1    A31,A7,A31                 ; c13

          SHR     .S1    A24,A7,A24                 ; c14
||        SHR     .S2    B26,B7,B26                 ; c14

          SHR     .S1    A25,A7,A25                 ; c15
||        SHR     .S2    B27,B7,B27                 ; c15

          PACK2   .L1    A25,A24,A20                ; c16
||        SHR     .S1    A26,A7,A26                 ; c16
||        PACK2   .L2    B27,B26,B21                ; c16
||        SHR     .S2    B30,B7,B30                 ; c16

          SHR     .S1    A27,A7,A27                 ; c17
||        SHR     .S2    B31,B7,B31                 ; c17

          SHR     .S2    B24,B7,B24                 ; c18
||        PACK2   .L1    A27,A26,A21                ; c18
||        SHR     .S1    A28,A7,A28                 ; c18
||        PACK2   .L2    B31,B30,B23                ; c18

          SHR     .S2    B25,B7,B25                 ; c19
||        SHR     .S1    A29,A7,A29                 ; c19

          PACK2   .L2    B25,B24,B20                ; c20
||        SHR     .S2    B28,B7,B28                 ; c20
||        PACK2   .L1    A29,A28,A22                ; c20
||        SHR     .S1    A30,A7,A30                 ; c20
||        MV      .D1X   B21,A29                    ; c20

          PACKH2  .L2X   B20,A20,B24                ; c21
||        SHR     .S2    B29,B7,B29                 ; c21
||        SHR     .S1    A31,A7,A31                 ; c21
||        PACK2   .L1    A29,A21,A25                ; c21

          PACKH2  .S2X   B21,A21,B25                ; c22
||        PACK2   .L2    B29,B28,B22                ; c22
||        PACK2   .L1    A31,A30,A23                ; c22
||        MV      .S1X   B23,A31                    ; c22

          MV      .L1X   B20,A28                    ; c23
||        PACKH2  .L2X   B22,A22,B26                ; c23
||        SHR2    .S2    B24,1,B20                  ; c23
||        PACK2   .S1    A31,A23,A27                ; c23

          MV      .L1X   B22,A30                    ; c24
||        SUB2    .D2    B26,B25,B28                ; c24
||        PACKH2  .L2X   B23,A23,B27                ; c24
||        SHR2    .S2    B25,1,B21                  ; c24
||        PACK2   .S1    A28,A20,A24                ; c24

          ADD2    .L2    B24,B20,B20                ; c25
||        SHR2    .S2    B26,1,B22                  ; c25
||        ADD2    .D2    B25,B21,B21                ; c25
||        PACK2   .L1    A30,A22,A26                ; c25
||        SHR2    .S1    A25,1,A28                  ; c25

          ADD2    .L2    B24,B27,B29                ; c26
||        SHR2    .S2    B27,1,B23                  ; c26
||        ADD2    .D2    B26,B22,B22                ; c26
||        ADD2    .L1    A24,A26,A20                ; c26
||        SUB2    .D1    A24,A26,A21                ; c26
||        SHR2    .S1    A27,1,A29                  ; c26

          SUB2    .L2    B27,B24,B30                ; c27
||        ADD2    .S2    B27,B23,B23                ; c27
||        ADD2    .D2    B25,B26,B31                ; c27
||        SUB2    .L1    A28,A27,A22                ; c27
||        ADD2    .S1    A25,A29,A23                ; c27

          SUB2    .L2    B29,B21,B25                ; c28
||        SUB2    .S2    B28,B23,B24                ; c28
||        ADD2    .D2    B30,B22,B26                ; c28
||        ADD2    .L1    A20,A23,A24                ; c28
||        ADD2    .S1    A21,A22,A25                ; c28
||        SUB2    .D1    A21,A22,A26                ; c28

          ADD2    .L2    B31,B20,B27                ; c29
||        SHR2    .S2    B24,2,B20                  ; c29
||        SUB2    .L1    A20,A23,A27                ; c29

          SHR2    .S2    B25,2,B21                  ; c30
||        SUB2    .L2    B27,B20,B31                ; c30

          SHR2    .S2    B26,2,B22                  ; c31
||        SUB2    .L2    B21,B26,B30                ; c31
||        MV      .D2X   A25,B26                    ; c31

          ADD2    .L1X   A24,B31,A20                ; c32
||        SHR2    .S2    B27,2,B23                  ; c32
||        ADD2    .L2    B25,B22,B29                ; c32
||        MV      .D2X   A26,B25                    ; c32

          ADD2    .L1X   A25,B30,A21                ; c33
||        ADD2    .L2    B24,B23,B28                ; c33
||        MV      .S2X   A27,B24                    ; c33
||        SUB2    .D2    B25,B29,B21                ; c33

          ADD2    .L1X   A26,B29,A22                ; c34
||        PACKH2  .S1    A21,A20,A28                ; c34
||        MV      .L2X   A24,B27                    ; c34
||        SUB2    .S2    B24,B28,B20                ; c34
||        SUB2    .D2    B26,B30,B22                ; c34

          ADD2    .L1X   A27,B28,A23                ; c35
||        PACK2   .S1    A21,A20,A24                ; c35
||        SUB2    .L2    B27,B31,B23                ; c35
||        BDEC    .S2    _iq8_p1,B0                 ; c35

          PACK2   .S1    A23,A22,A25                ; c36
||        PACKH2  .L1    A23,A22,A29                ; c36
||        MV      .D2X   A28,B24                    ; c36
||        PACK2   .L2    B21,B20,B28                ; c36
||        PACK2   .S2    B23,B22,B29                ; c36

          STDW    .D1T1  A25:A24,*+A5[0]            ; c37
||        PACKH2  .L2    B21,B20,B26                ; c37
||        PACKH2  .S2    B23,B22,B27                ; c37

          MV      .L2X   A29,B25                    ; c38
||        MV      .L1X   B28,A26                    ; c38
||        STDW    .D2T2  B27:B26,*+B5[1]            ; c38

          STDW    .D2T2  B25:B24,*+B5[0]            ; c39
||        MV      .L1X   B29,A27                    ; c39
||        ADDK    .S2    32,B5                      ; c39

          STDW    .D1T1  A27:A26,*+A5[1]            ; c40
||        ADDK    .S1    32,A5                      ; c40



          ADD     .D2    B15, 8, B5
||        MVKL    .S1    0x0020, A30
||        MVK     .S2    2, B0
          MV      .L1X   B5, A5
||        MVKH    .S1    0x00200000, A30

_iq8_p2:
; ---- pass 2 (columns): 23 cycles per iteration, no cross-path stall ----
          LDW     .D2T2  *+B5[4],B24                ; c1
||        LDW     .D1T1  *+A5[8],A25                ; c1

          LDW     .D2T2  *+B5[12],B25               ; c2
||        LDW     .D1T1  *+A5[24],A27               ; c2

          LDW     .D1T1  *+A5[0],A24                ; c3
||        LDW     .D2T2  *+B5[20],B26               ; c3

          LDW     .D1T1  *+A5[16],A26               ; c4
||        LDW     .D2T2  *+B5[28],B27               ; c4

          NOP                                   ; c5

          SHR2    .S1    A25,1,A28                  ; c6
||        SHR2    .S2    B24,1,B20                  ; c6

          SHR2    .S1    A27,1,A29                  ; c7
||        SUB2    .L1    A28,A27,A22                ; c7
||        SHR2    .S2    B25,1,B21                  ; c7
||        ADD2    .L2    B24,B20,B20                ; c7

          ADD2    .L1    A25,A29,A23                ; c8
||        SHR2    .S2    B26,1,B22                  ; c8
||        ADD2    .L2    B25,B21,B21                ; c8
||        SUB2    .D2    B26,B25,B28                ; c8

          ADD2    .L1    A24,A26,A20                ; c9
||        SUB2    .S1    A24,A26,A21                ; c9
||        SHR2    .S2    B27,1,B23                  ; c9
||        ADD2    .L2    B26,B22,B22                ; c9
||        ADD2    .D2    B24,B27,B29                ; c9

          ADD2    .L1    A20,A23,A24                ; c10
||        ADD2    .S1    A21,A22,A25                ; c10
||        SUB2    .D1    A21,A22,A26                ; c10
||        ADD2    .L2    B27,B23,B23                ; c10
||        SUB2    .S2    B27,B24,B30                ; c10
||        ADD2    .D2    B25,B26,B31                ; c10

          SUB2    .L1    A20,A23,A27                ; c11
||        ADD2    .S1    A24,A30,A24                ; c11
||        ADD2    .D1    A25,A30,A25                ; c11
||        SUB2    .L2    B28,B23,B24                ; c11
||        SUB2    .S2    B29,B21,B25                ; c11
||        ADD2    .D2    B30,B22,B26                ; c11

          ADD2    .L1    A26,A30,A26                ; c12
||        ADD2    .S1    A27,A30,A27                ; c12
||        ADD2    .L2    B31,B20,B27                ; c12
||        SHR2    .S2    B24,2,B20                  ; c12

          SHR2    .S2    B25,2,B21                  ; c13
||        SUB2    .L2    B27,B20,B31                ; c13

          SHR2    .S2    B26,2,B22                  ; c14
||        SUB2    .L2    B21,B26,B30                ; c14
||        MV      .D2X   A25,B26                    ; c14

          ADD2    .L1X   A24,B31,A20                ; c15
||        SHR2    .S2    B27,2,B23                  ; c15
||        ADD2    .L2    B25,B22,B29                ; c15
||        MV      .D2X   A26,B25                    ; c15

          ADD2    .L1X   A25,B30,A21                ; c16
||        SHR2    .S1    A20,6,A20                  ; c16
||        ADD2    .L2    B24,B23,B28                ; c16
||        MV      .S2X   A27,B24                    ; c16
||        SUB2    .D2    B25,B29,B21                ; c16

          ADD2    .L1X   A26,B29,A22                ; c17
||        SHR2    .S1    A21,6,A21                  ; c17
||        STW     .D1T1  A20,*+A5[0]                ; c17
||        MV      .L2X   A24,B27                    ; c17
||        SUB2    .S2    B24,B28,B20                ; c17
||        SUB2    .D2    B26,B30,B22                ; c17

          ADD2    .L1X   A27,B28,A23                ; c18
||        SHR2    .S1    A22,6,A22                  ; c18
||        STW     .D1T1  A21,*+A5[4]                ; c18
||        SUB2    .L2    B27,B31,B23                ; c18
||        BDEC    .S2    _iq8_p2,B0                 ; c18

          SHR2    .S1    A23,6,A23                  ; c19
||        SHR2    .S2    B20,6,B20                  ; c19
||        STW     .D1T1  A22,*+A5[8]                ; c19

          STW     .D2T2  B20,*+B5[16]               ; c20
||        STW     .D1T1  A23,*+A5[12]               ; c20
||        SHR2    .S2    B21,6,B21                  ; c20
||        ADD     .L1    A5,4,A5                    ; c20

          SHR2    .S2    B22,6,B22                  ; c21
||        STW     .D2T2  B21,*+B5[20]               ; c21

          SHR2    .S2    B23,6,B23                  ; c22
||        STW     .D2T2  B22,*+B5[24]               ; c22

          STW     .D2T2  B23,*+B5[28]               ; c23
||        ADD     .L2    B5,4,B5                    ; c23



          ADD     .D2    B15, 8, B6
||        ADD     .L2X   B4, A4, B5
||        SHL     .S2    B4, 1, B8
||        SHL     .S1X   B4, 1, A8
          MV      .L1X   B6, A5
||        ADDK    .S2    16, B6
||        MVK     .L2    2, B0

_iq8_p3:
          LDDW    .D1T1  *A4, A21:A20               ; c1
||        LDDW    .D2T2  *B5, B21:B20               ; c1

          LDDW    .D1T1  *+A5[0], A23:A22           ; c2
||        LDDW    .D2T2  *+B6[0], B23:B22           ; c2

          LDDW    .D1T1  *+A5[1], A25:A24           ; c3
||        LDDW    .D2T2  *+B6[1], B25:B24           ; c3
||        ADDK    .S1    32, A5                     ; c3
||        ADDK    .S2    32, B6                     ; c3

          NOP                                   ; c4

          NOP                                   ; c5

          UNPKLU4 .L1    A20, A26                   ; c6
||        UNPKLU4 .L2    B20, B26                   ; c6

          UNPKHU4 .L1    A20, A27                   ; c7
||        ADD2    .S1    A26, A22, A26              ; c7
||        UNPKHU4 .L2    B20, B27                   ; c7
||        ADD2    .S2    B26, B22, B26              ; c7

          UNPKLU4 .L1    A21, A28                   ; c8
||        ADD2    .S1    A27, A23, A27              ; c8
||        UNPKLU4 .L2    B21, B28                   ; c8
||        ADD2    .D2    B27, B23, B27              ; c8
||        BDEC    .S2    _iq8_p3, B0                ; c8

          UNPKHU4 .L1    A21, A29                   ; c9
||        ADD2    .S1    A28, A24, A28              ; c9
||        UNPKHU4 .L2    B21, B29                   ; c9
||        ADD2    .S2    B28, B24, B28              ; c9

          ADD2    .L1    A29, A25, A29              ; c10
||        SPACKU4 .S1    A27, A26, A20              ; c10
||        ADD2    .L2    B29, B25, B29              ; c10
||        SPACKU4 .S2    B27, B26, B20              ; c10

          SPACKU4 .S1    A29, A28, A21              ; c11
||        SPACKU4 .S2    B29, B28, B21              ; c11

          STDW    .D1T1  A21:A20, *A4               ; c12
||        STDW    .D2T2  B21:B20, *B5               ; c12

          ADD     .L1    A4, A8, A4                 ; c13
||        ADD     .L2    B5, B8, B5                 ; c13



          B       .S2    B3
          ADDK    .S2    136, B15
          NOP     4
