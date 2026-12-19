; sobel_tiled.asm - 64x64 cache-tiled, row-order, 4x unrolled AVX2 Sobel 3x3 kernel
; uint64_t sobel_tiled(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
;   rdi = src, rsi = dst, edx = width, ecx = height, r8d = stride
;
;   Design for Core Ultra 9 285H (48 KiB L1d on P-core):
;   1. Outer loops tile the interior [1..width-2] x [1..height-2] in 64x64 blocks.
;   2. Per tile, convert (th+2)x(tw+2) RGBA input to grayscale once into a 64-byte-aligned
;      L1d stack buffer luma[66][80] (5,280 bytes) using AVX2 sequential loads.
;   3. Compute 3x3 Sobel from luma[][] in row order with 4x unrolled 16-pixel AVX2 chunks
;      (64 pixels = full tile row per unrolled step), blending original Alpha.
;   4. Zero RGB (preserving Alpha) on the 1-pixel outer image border.

bits 64
default rel

section .rodata
align 32
sobel_weights:
    times 4 dw 77, 150, 29, 0
sobel_luma_pack:
    times 2 db 0, 4, 8, 12, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80
sobel_rgb_dup:
    times 2 db 0, 0, 0, 0x80, 4, 4, 4, 0x80, 8, 8, 8, 0x80, 12, 12, 12, 0x80
sobel_alpha_mask:
    times 8 dd 0xFF000000

section .text

; Process 16 Sobel interior pixels at luma column offset (%1), src/dst byte offset (%1 * 4)
; Requires: r8=luma_r0, r9=luma_r1, r10=luma_r2, rbx=src_row, r11=dst_row
; Constants: ymm12=alpha_mask, ymm13=rgb_dup
; Clobbers: ymm0..ymm7, rax
%macro SOBEL_16PX 1
    ; Load 16 uint8 values as 16 int16s from top/bottom corners
    vpmovzxbw ymm0, [r8  + (%1) + 0]    ; p00
    vpmovzxbw ymm1, [r8  + (%1) + 2]    ; p02
    vpmovzxbw ymm2, [r10 + (%1) + 0]    ; p20
    vpmovzxbw ymm3, [r10 + (%1) + 2]    ; p22

    ; Gx corners = (p02 - p00) + (p22 - p20)
    vpsubw    ymm4, ymm1, ymm0
    vpsubw    ymm5, ymm3, ymm2
    vpaddw    ymm4, ymm4, ymm5

    ; Gy corners = (p20 - p00) + (p22 - p02)
    vpsubw    ymm6, ymm2, ymm0
    vpsubw    ymm7, ymm3, ymm1
    vpaddw    ymm6, ymm6, ymm7

    ; Gx middle += 2 * (p12 - p10)
    vpmovzxbw ymm0, [r9  + (%1) + 0]    ; p10
    vpmovzxbw ymm1, [r9  + (%1) + 2]    ; p12
    vpsubw    ymm1, ymm1, ymm0
    vpsllw    ymm1, ymm1, 1
    vpaddw    ymm4, ymm4, ymm1

    ; Gy middle += 2 * (p21 - p01)
    vpmovzxbw ymm0, [r8  + (%1) + 1]    ; p01
    vpmovzxbw ymm1, [r10 + (%1) + 1]    ; p21
    vpsubw    ymm1, ymm1, ymm0
    vpsllw    ymm1, ymm1, 1
    vpaddw    ymm6, ymm6, ymm1

    ; mag = clamp255(|Gx| + |Gy|)
    vpabsw    ymm4, ymm4
    vpabsw    ymm6, ymm6
    vpaddw    ymm4, ymm4, ymm6
    vextracti128 xmm5, ymm4, 1
    vpackuswb xmm4, xmm4, xmm5          ; 16 uint8 magnitudes in xmm4

    ; First 8 pixels -> [mag, mag, mag, A]
    vpmovzxbd ymm0, xmm4
    vpshufb   ymm0, ymm0, ymm13
    vmovdqu   ymm1, [rbx + (%1)*4 + 0]
    vpand     ymm1, ymm1, ymm12
    vpor      ymm0, ymm0, ymm1
    vmovdqu   [r11 + (%1)*4 + 0], ymm0

    ; Next 8 pixels -> [mag, mag, mag, A]
    vpsrldq   xmm5, xmm4, 8
    vpmovzxbd ymm0, xmm5
    vpshufb   ymm0, ymm0, ymm13
    vmovdqu   ymm1, [rbx + (%1)*4 + 32]
    vpand     ymm1, ymm1, ymm12
    vpor      ymm0, ymm0, ymm1
    vmovdqu   [r11 + (%1)*4 + 32], ymm0
%endmacro

global sobel_tiled
sobel_tiled:
    push    rbp
    mov     rbp, rsp
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15

    ; Allocate locals (64 bytes) + luma[66][80] (5280 bytes), 64-byte aligned
    sub     rsp, 5408
    and     rsp, -64
    ; Stack map relative to r15-saved area: we store locals at [rbp - 48 .. rbp - 112]
    ; Wait: we only pushed 5 callee-saved regs (rbp-8 .. rbp-40).
    ; Let's put locals in a dedicated struct at [rsp + 5280]!
    ; [rsp + 0 .. 5279]      = luma[66][80]
    ; [rsp + 5280]            = width (qword)
    ; [rsp + 5288]            = height (qword)
    ; [rsp + 5296]            = stride (qword)
    ; [rsp + 5304]            = src_base (qword)
    ; [rsp + 5312]            = dst_base (qword)
    ; [rsp + 5320]            = ty (qword)
    ; [rsp + 5328]            = tx (qword)
    ; [rsp + 5336]            = th (qword)
    ; [rsp + 5344]            = tw (qword)

    test    edx, edx
    jle     .invalid
    test    ecx, ecx
    jle     .invalid

    movsxd  rax, edx
    mov     [rsp + 5280], rax   ; width
    movsxd  rax, ecx
    mov     [rsp + 5288], rax   ; height
    movsxd  rax, r8d
    mov     [rsp + 5296], rax   ; stride
    mov     [rsp + 5304], rdi   ; src_base
    mov     [rsp + 5312], rsi   ; dst_base

    ; Handle tiny images (< 3 in either dimension): border-only pass
    cmp     edx, 3
    jl      .border_only
    cmp     ecx, 3
    jl      .border_only

    ; Load SIMD constants
    vpxor   ymm15, ymm15, ymm15
    vmovdqa ymm14, [rel sobel_weights]
    vmovdqa ymm13, [rel sobel_rgb_dup]
    vmovdqa ymm12, [rel sobel_alpha_mask]
    vmovdqa ymm11, [rel sobel_luma_pack]

    ; Outer tile loop: ty = 1 .. height - 2, step 64
    mov     qword [rsp + 5320], 1

.ty_loop:
    mov     rax, [rsp + 5320]   ; ty
    mov     rcx, [rsp + 5288]   ; height
    dec     rcx                 ; height - 1
    cmp     rax, rcx
    jge     .borders

    ; th = min(64, (height - 1) - ty)
    sub     rcx, rax
    cmp     rcx, 64
    jle     .th_ok
    mov     rcx, 64
.th_ok:
    mov     [rsp + 5336], rcx   ; th

    ; Inner tile loop: tx = 1 .. width - 2, step 64
    mov     qword [rsp + 5328], 1

.tx_loop:
    mov     rax, [rsp + 5328]   ; tx
    mov     rcx, [rsp + 5280]   ; width
    dec     rcx                 ; width - 1
    cmp     rax, rcx
    jge     .next_ty

    ; tw = min(64, (width - 1) - tx)
    sub     rcx, rax
    cmp     rcx, 64
    jle     .tw_ok
    mov     rcx, 64
.tw_ok:
    mov     [rsp + 5344], rcx   ; tw

    ; =========================================================================
    ; PASS A: Convert (th + 2) x (tw + 2) RGBA tile at (tx-1, ty-1) into luma[][]
    ; =========================================================================
    mov     r12, [rsp + 5336]
    add     r12, 2              ; r12 = luma_rows = th + 2
    mov     r13, [rsp + 5344]
    add     r13, 2              ; r13 = luma_cols = tw + 2

    ; rbx = src_row_ptr for (tx - 1, ty - 1)
    mov     rax, [rsp + 5320]
    dec     rax                 ; ty - 1
    imul    rax, [rsp + 5296]   ; * stride
    mov     rcx, [rsp + 5328]
    dec     rcx                 ; tx - 1
    shl     rcx, 2              ; * 4
    add     rax, rcx
    mov     rbx, [rsp + 5304]
    add     rbx, rax

    mov     r10, rsp            ; r10 = &luma[0][0]
    mov     r14, [rsp + 5296]   ; r14 = stride
    xor     r15, r15            ; r15 = r = 0

.luma_row_loop:
    cmp     r15, r12
    jge     .sobel_pass

    xor     rcx, rcx            ; c = 0
    lea     rax, [r13 - 8]

.luma_vec8:
    cmp     rcx, rax
    jg      .luma_scalar

    vmovdqu    ymm0, [rbx + rcx*4]
    vpunpcklbw ymm1, ymm0, ymm15
    vpunpckhbw ymm2, ymm0, ymm15
    vpmaddwd   ymm1, ymm1, ymm14
    vpmaddwd   ymm2, ymm2, ymm14
    vphaddd    ymm1, ymm1, ymm2
    vpsrld     ymm1, ymm1, 8
    vpshufb    ymm1, ymm1, ymm11
    vextracti128 xmm2, ymm1, 1
    vpunpckldq xmm1, xmm1, xmm2
    vmovq      [r10 + rcx], xmm1

    add     rcx, 8
    jmp     .luma_vec8

.luma_scalar:
    cmp     rcx, r13
    jge     .luma_next_row

    movzx   eax, byte [rbx + rcx*4 + 0]
    imul    eax, 77
    movzx   edx, byte [rbx + rcx*4 + 1]
    imul    edx, 150
    add     eax, edx
    movzx   edx, byte [rbx + rcx*4 + 2]
    imul    edx, 29
    add     eax, edx
    shr     eax, 8
    mov     byte [r10 + rcx], al

    inc     rcx
    jmp     .luma_scalar

.luma_next_row:
    add     rbx, r14
    add     r10, 80             ; Next row of luma[66][80]
    inc     r15
    jmp     .luma_row_loop

    ; =========================================================================
    ; PASS B: 3x3 Sobel from L1d luma[66][80], 4x unrolled (64 px) + 16px + scalar
    ; =========================================================================
.sobel_pass:
    mov     r12, [rsp + 5336]   ; th
    mov     r13, [rsp + 5344]   ; tw

    ; Compute src_row (rbx) and dst_row (r11) at (tx, ty)
    mov     rax, [rsp + 5320]   ; ty
    imul    rax, r14            ; * stride
    mov     rcx, [rsp + 5328]   ; tx
    shl     rcx, 2
    add     rax, rcx
    mov     rbx, [rsp + 5304]
    add     rbx, rax            ; rbx = src_row at (tx, ty)
    mov     r11, [rsp + 5312]
    add     r11, rax            ; r11 = dst_row at (tx, ty)

    mov     r8,  rsp            ; luma row 0 (r - 1)
    lea     r9,  [rsp + 80]     ; luma row 1 (r)
    lea     r10, [rsp + 160]    ; luma row 2 (r + 1)

    xor     r15, r15            ; r = 0 .. th - 1

.sobel_row_loop:
    cmp     r15, r12
    jge     .next_tx

    ; Fast path: full 64-pixel tile row (4x unrolled 16-px AVX2 = 64 pixels at once)
    cmp     r13, 64
    jl      .sobel_vec16_start

    SOBEL_16PX 0
    SOBEL_16PX 16
    SOBEL_16PX 32
    SOBEL_16PX 48
    jmp     .sobel_next_row

.sobel_vec16_start:
    xor     rcx, rcx            ; c = 0
    lea     rax, [r13 - 16]

.sobel_vec16_loop:
    cmp     rcx, rax
    jg      .sobel_scalar_tail

    ; Inline 16px step using r8+rcx, r9+rcx, r10+rcx, rbx+rcx*4, r11+rcx*4
    push    r8
    push    r9
    push    r10
    push    rbx
    push    r11
    add     r8,  rcx
    add     r9,  rcx
    add     r10, rcx
    lea     rdx, [rcx*4]
    add     rbx, rdx
    add     r11, rdx
    SOBEL_16PX 0
    pop     r11
    pop     rbx
    pop     r10
    pop     r9
    pop     r8

    add     rcx, 16
    jmp     .sobel_vec16_loop

.sobel_scalar_tail:
    cmp     rcx, r13
    jge     .sobel_next_row

    ; Scalar Sobel for remaining columns of edge tile
    ; Gx = (p02 - p00) + 2*(p12 - p10) + (p22 - p20)
    movzx   eax, byte [r8  + rcx + 2]
    movzx   edx, byte [r8  + rcx + 0]
    sub     eax, edx
    movzx   esi, byte [r10 + rcx + 2]
    movzx   edx, byte [r10 + rcx + 0]
    sub     esi, edx
    add     eax, esi
    movzx   esi, byte [r9  + rcx + 2]
    movzx   edx, byte [r9  + rcx + 0]
    sub     esi, edx
    shl     esi, 1
    add     eax, esi            ; eax = Gx
    cdq
    xor     eax, edx
    sub     eax, edx
    mov     edi, eax            ; edi = |Gx|

    ; Gy = (p20 - p00) + 2*(p21 - p01) + (p22 - p02)
    movzx   eax, byte [r10 + rcx + 0]
    movzx   edx, byte [r8  + rcx + 0]
    sub     eax, edx
    movzx   esi, byte [r10 + rcx + 2]
    movzx   edx, byte [r8  + rcx + 2]
    sub     esi, edx
    add     eax, esi
    movzx   esi, byte [r10 + rcx + 1]
    movzx   edx, byte [r8  + rcx + 1]
    sub     esi, edx
    shl     esi, 1
    add     eax, esi            ; eax = Gy
    cdq
    xor     eax, edx
    sub     eax, edx
    add     eax, edi            ; |Gx| + |Gy|

    cmp     eax, 255
    mov     edx, 255
    cmovg   eax, edx

    mov     byte [r11 + rcx*4 + 0], al
    mov     byte [r11 + rcx*4 + 1], al
    mov     byte [r11 + rcx*4 + 2], al
    mov     dl,  byte [rbx + rcx*4 + 3]
    mov     byte [r11 + rcx*4 + 3], dl

    inc     rcx
    jmp     .sobel_scalar_tail

.sobel_next_row:
    add     r8,  80
    add     r9,  80
    add     r10, 80
    add     rbx, r14
    add     r11, r14
    inc     r15
    jmp     .sobel_row_loop

.next_tx:
    add     qword [rsp + 5328], 64
    jmp     .tx_loop

.next_ty:
    add     qword [rsp + 5320], 64
    jmp     .ty_loop

    ; =========================================================================
    ; BORDER PASS: Set RGB=0, keep Alpha on outer 1-pixel border
    ; =========================================================================
.borders:
    mov     r12, [rsp + 5280]   ; width
    mov     r13, [rsp + 5288]   ; height
    mov     r14, [rsp + 5296]   ; stride
    mov     r10, [rsp + 5304]   ; src_base
    mov     r11, [rsp + 5312]   ; dst_base

    ; Top row (y = 0) and bottom row (y = height - 1)
    mov     rax, r13
    dec     rax
    imul    rax, r14
    lea     r8,  [r10 + rax]    ; src bottom row
    lea     r9,  [r11 + rax]    ; dst bottom row

    xor     rcx, rcx
.border_horiz:
    cmp     rcx, r12
    jge     .border_vert_init

    mov     eax, [r10 + rcx*4]
    and     eax, 0xFF000000
    mov     [r11 + rcx*4], eax

    mov     eax, [r8 + rcx*4]
    and     eax, 0xFF000000
    mov     [r9 + rcx*4], eax

    inc     rcx
    jmp     .border_horiz

.border_vert_init:
    mov     rcx, 1
    lea     rdx, [r13 - 1]      ; height - 1
    lea     rsi, [r12 - 1]
    shl     rsi, 2              ; (width - 1) * 4

.border_vert:
    cmp     rcx, rdx
    jge     .done

    mov     rax, rcx
    imul    rax, r14
    ; Left col (x = 0)
    mov     ebx, [r10 + rax]
    and     ebx, 0xFF000000
    mov     [r11 + rax], ebx
    ; Right col (x = width - 1)
    add     rax, rsi
    mov     ebx, [r10 + rax]
    and     ebx, 0xFF000000
    mov     [r11 + rax], ebx

    inc     rcx
    jmp     .border_vert

.border_only:
    ; Used when width < 3 or height < 3: clear RGB, preserve Alpha for all pixels
    mov     r12, [rsp + 5280]
    mov     r13, [rsp + 5288]
    mov     r14, [rsp + 5296]
    mov     r10, [rsp + 5304]
    mov     r11, [rsp + 5312]
    xor     r15, r15
.bo_row:
    cmp     r15, r13
    jge     .done
    xor     rcx, rcx
.bo_col:
    cmp     rcx, r12
    jge     .bo_next
    mov     eax, [r10 + rcx*4]
    and     eax, 0xFF000000
    mov     [r11 + rcx*4], eax
    inc     rcx
    jmp     .bo_col
.bo_next:
    add     r10, r14
    add     r11, r14
    inc     r15
    jmp     .bo_row

.done:
    vzeroupper
    mov     rax, [rsp + 5280]
    imul    rax, [rsp + 5288]
    jmp     .epilogue

.invalid:
    xor     rax, rax

.epilogue:
    lea     rsp, [rbp - 40]
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    pop     rbp
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
