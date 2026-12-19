; blur_tiled.asm - 64x64 cache-tiled, separable (H+V), 4x unrolled AVX2 Box Blur 3x3
; uint64_t blur_tiled(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
;   rdi = src, rsi = dst, edx = width, ecx = height, r8d = stride
;
;   Design for Core Ultra 9 285H (48 KiB L1d on P-core):
;   1. Outer loops tile interior [1..width-2] x [1..height-2] in 64x64 blocks.
;   2. Horizontal pass sums 3 horizontal RGBA neighbors per pixel into an L1d-resident
;      64-byte-aligned stack buffer hsum[66][64][4] (33,792 bytes, uint16 per channel),
;      using 4x unrolled AVX2 (16 pixels = 64 bytes/iter).
;   3. Vertical pass adds 3 vertical hsum rows, divides by 9 via exact fixed-point
;      multiply-high (vpmulhuw by 7282 -> (sum * 7282) >> 16 == sum / 9 for 0..2295),
;      packs uint16 -> uint8, and merges original center Alpha.
;   4. Border pixels copy src -> dst.

bits 64
default rel

section .rodata
align 32
blur_div9_magic:
    times 16 dw 7282
blur_rgb_mask:
    times 8 dd 0x00FFFFFF
blur_alpha_mask:
    times 8 dd 0xFF000000

section .text

global blur_tiled
blur_tiled:
    push    rbp
    mov     rbp, rsp
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15

    ; Allocate hsum[66][64][4] (33,792 bytes) + 128 bytes locals, 64-byte aligned
    sub     rsp, 33984
    and     rsp, -64
    ; [rsp + 0 .. 33791]    = hsum[66][64][4] (512 bytes/row)
    ; [rsp + 33792]         = width
    ; [rsp + 33800]         = height
    ; [rsp + 33808]         = stride
    ; [rsp + 33816]         = src_base
    ; [rsp + 33824]         = dst_base
    ; [rsp + 33832]         = ty
    ; [rsp + 33840]         = tx
    ; [rsp + 33848]         = th
    ; [rsp + 33856]         = tw

    test    edx, edx
    jle     .invalid
    test    ecx, ecx
    jle     .invalid

    movsxd  rax, edx
    mov     [rsp + 33792], rax
    movsxd  rax, ecx
    mov     [rsp + 33800], rax
    movsxd  rax, r8d
    mov     [rsp + 33808], rax
    mov     [rsp + 33816], rdi
    mov     [rsp + 33824], rsi

    ; Tiny images (< 3 px in either dimension): copy all pixels directly
    cmp     edx, 3
    jl      .copy_all
    cmp     ecx, 3
    jl      .copy_all

    vmovdqa ymm14, [rel blur_div9_magic]
    vmovdqa ymm13, [rel blur_rgb_mask]
    vmovdqa ymm12, [rel blur_alpha_mask]

    ; ty = 1 .. height - 2, step 64
    mov     qword [rsp + 33832], 1

.ty_loop:
    mov     rax, [rsp + 33832]
    mov     rcx, [rsp + 33800]
    dec     rcx
    cmp     rax, rcx
    jge     .borders

    sub     rcx, rax
    cmp     rcx, 64
    jle     .th_ok
    mov     rcx, 64
.th_ok:
    mov     [rsp + 33848], rcx  ; th

    ; tx = 1 .. width - 2, step 64
    mov     qword [rsp + 33840], 1

.tx_loop:
    mov     rax, [rsp + 33840]
    mov     rcx, [rsp + 33792]
    dec     rcx
    cmp     rax, rcx
    jge     .next_ty

    sub     rcx, rax
    cmp     rcx, 64
    jle     .tw_ok
    mov     rcx, 64
.tw_ok:
    mov     [rsp + 33856], rcx  ; tw

    ; =========================================================================
    ; PASS 1 (Horizontal): hsum[r][c] = src(tx+c-1, ty-1+r) + center + right
    ; For r = 0 .. th + 1, c = 0 .. tw - 1
    ; =========================================================================
    mov     r12, [rsp + 33848]
    add     r12, 2              ; r12 = th + 2 rows
    mov     r13, [rsp + 33856]  ; r13 = tw cols
    mov     r14, [rsp + 33808]  ; r14 = stride

    ; rbx = src_row at (tx, ty - 1)
    mov     rax, [rsp + 33832]
    dec     rax
    imul    rax, r14
    mov     rcx, [rsp + 33840]
    shl     rcx, 2
    add     rax, rcx
    mov     rbx, [rsp + 33816]
    add     rbx, rax

    mov     r10, rsp            ; r10 = hsum row ptr
    xor     r15, r15            ; r = 0

.h_row_loop:
    cmp     r15, r12
    jge     .v_pass_init

    xor     rcx, rcx            ; c = 0

    ; 4x unrolled AVX2: 16 pixels (64 bytes) per iteration
    lea     rax, [r13 - 16]
.h_vec16_loop:
    cmp     rcx, rax
    jg      .h_vec4_check

    ; Chain 0 (c + 0..3)
    vpmovzxbw ymm0, [rbx + rcx*4 - 4]
    vpmovzxbw ymm1, [rbx + rcx*4 + 0]
    vpmovzxbw ymm2, [rbx + rcx*4 + 4]
    ; Chain 1 (c + 4..7)
    vpmovzxbw ymm3, [rbx + rcx*4 + 12]
    vpmovzxbw ymm4, [rbx + rcx*4 + 16]
    vpmovzxbw ymm5, [rbx + rcx*4 + 20]
    ; Chain 2 (c + 8..11)
    vpmovzxbw ymm6, [rbx + rcx*4 + 28]
    vpmovzxbw ymm7, [rbx + rcx*4 + 32]
    vpmovzxbw ymm8, [rbx + rcx*4 + 36]
    ; Chain 3 (c + 12..15)
    vpmovzxbw ymm9,  [rbx + rcx*4 + 44]
    vpmovzxbw ymm10, [rbx + rcx*4 + 48]
    vpmovzxbw ymm11, [rbx + rcx*4 + 52]

    vpaddw  ymm0, ymm0, ymm1
    vpaddw  ymm3, ymm3, ymm4
    vpaddw  ymm6, ymm6, ymm7
    vpaddw  ymm9, ymm9, ymm10

    vpaddw  ymm0, ymm0, ymm2
    vpaddw  ymm3, ymm3, ymm5
    vpaddw  ymm6, ymm6, ymm8
    vpaddw  ymm9, ymm9, ymm11

    vmovdqa [r10 + rcx*8 + 0],  ymm0
    vmovdqa [r10 + rcx*8 + 32], ymm3
    vmovdqa [r10 + rcx*8 + 64], ymm6
    vmovdqa [r10 + rcx*8 + 96], ymm9

    add     rcx, 16
    jmp     .h_vec16_loop

.h_vec4_check:
    lea     rax, [r13 - 4]
.h_vec4_loop:
    cmp     rcx, rax
    jg      .h_scalar_tail

    vpmovzxbw ymm0, [rbx + rcx*4 - 4]
    vpmovzxbw ymm1, [rbx + rcx*4 + 0]
    vpmovzxbw ymm2, [rbx + rcx*4 + 4]
    vpaddw    ymm0, ymm0, ymm1
    vpaddw    ymm0, ymm0, ymm2
    vmovdqa   [r10 + rcx*8], ymm0

    add     rcx, 4
    jmp     .h_vec4_loop

.h_scalar_tail:
    cmp     rcx, r13
    jge     .h_next_row

    ; R, G, B uint16 horizontal sums
    movzx   eax, byte [rbx + rcx*4 - 4]
    movzx   edx, byte [rbx + rcx*4 + 0]
    add     eax, edx
    movzx   edx, byte [rbx + rcx*4 + 4]
    add     eax, edx
    mov     word [r10 + rcx*8 + 0], ax

    movzx   eax, byte [rbx + rcx*4 - 3]
    movzx   edx, byte [rbx + rcx*4 + 1]
    add     eax, edx
    movzx   edx, byte [rbx + rcx*4 + 5]
    add     eax, edx
    mov     word [r10 + rcx*8 + 2], ax

    movzx   eax, byte [rbx + rcx*4 - 2]
    movzx   edx, byte [rbx + rcx*4 + 2]
    add     eax, edx
    movzx   edx, byte [rbx + rcx*4 + 6]
    add     eax, edx
    mov     word [r10 + rcx*8 + 4], ax

    inc     rcx
    jmp     .h_scalar_tail

.h_next_row:
    add     rbx, r14
    add     r10, 512            ; Next hsum row (64 * 8 bytes)
    inc     r15
    jmp     .h_row_loop

    ; =========================================================================
    ; PASS 2 (Vertical): sum 3 hsum rows, /9 via vpmulhuw 7282, pack & merge A
    ; =========================================================================
.v_pass_init:
    mov     r12, [rsp + 33848]  ; th
    mov     r13, [rsp + 33856]  ; tw

    ; rbx = src_row at (tx, ty), r11 = dst_row at (tx, ty)
    mov     rax, [rsp + 33832]
    imul    rax, r14
    mov     rcx, [rsp + 33840]
    shl     rcx, 2
    add     rax, rcx
    mov     rbx, [rsp + 33816]
    add     rbx, rax
    mov     r11, [rsp + 33824]
    add     r11, rax

    mov     r8,  rsp            ; hsum row 0
    lea     r9,  [rsp + 512]    ; hsum row 1
    lea     r10, [rsp + 1024]   ; hsum row 2

    xor     r15, r15            ; r = 0 .. th - 1

.v_row_loop:
    cmp     r15, r12
    jge     .next_tx

    xor     rcx, rcx            ; c = 0

    ; 4x unrolled 8-pixel AVX2 loop: 32 pixels (128 bytes) per iteration
    lea     rax, [r13 - 32]
.v_vec32_loop:
    cmp     rcx, rax
    jg      .v_vec8_check

    ; ---- Group A: pixels c + 0..7 ----
    vmovdqa   ymm0, [r8  + rcx*8 + 0]
    vmovdqa   ymm1, [r8  + rcx*8 + 32]
    vpaddw    ymm0, ymm0, [r9  + rcx*8 + 0]
    vpaddw    ymm1, ymm1, [r9  + rcx*8 + 32]
    vpaddw    ymm0, ymm0, [r10 + rcx*8 + 0]
    vpaddw    ymm1, ymm1, [r10 + rcx*8 + 32]

    ; ---- Group B: pixels c + 8..15 ----
    vmovdqa   ymm2, [r8  + rcx*8 + 64]
    vmovdqa   ymm3, [r8  + rcx*8 + 96]
    vpaddw    ymm2, ymm2, [r9  + rcx*8 + 64]
    vpaddw    ymm3, ymm3, [r9  + rcx*8 + 96]
    vpaddw    ymm2, ymm2, [r10 + rcx*8 + 64]
    vpaddw    ymm3, ymm3, [r10 + rcx*8 + 96]

    ; ---- Group C: pixels c + 16..23 ----
    vmovdqa   ymm4, [r8  + rcx*8 + 128]
    vmovdqa   ymm5, [r8  + rcx*8 + 160]
    vpaddw    ymm4, ymm4, [r9  + rcx*8 + 128]
    vpaddw    ymm5, ymm5, [r9  + rcx*8 + 160]
    vpaddw    ymm4, ymm4, [r10 + rcx*8 + 128]
    vpaddw    ymm5, ymm5, [r10 + rcx*8 + 160]

    ; ---- Group D: pixels c + 24..31 ----
    vmovdqa   ymm6, [r8  + rcx*8 + 192]
    vmovdqa   ymm7, [r8  + rcx*8 + 224]
    vpaddw    ymm6, ymm6, [r9  + rcx*8 + 192]
    vpaddw    ymm7, ymm7, [r9  + rcx*8 + 224]
    vpaddw    ymm6, ymm6, [r10 + rcx*8 + 192]
    vpaddw    ymm7, ymm7, [r10 + rcx*8 + 224]

    ; Exact integer divide by 9: (sum * 7282) >> 16
    vpmulhuw  ymm0, ymm0, ymm14
    vpmulhuw  ymm1, ymm1, ymm14
    vpmulhuw  ymm2, ymm2, ymm14
    vpmulhuw  ymm3, ymm3, ymm14
    vpmulhuw  ymm4, ymm4, ymm14
    vpmulhuw  ymm5, ymm5, ymm14
    vpmulhuw  ymm6, ymm6, ymm14
    vpmulhuw  ymm7, ymm7, ymm14

    ; Pack uint16 -> uint8 and fix cross-lane qword order
    vpackuswb ymm0, ymm0, ymm1
    vpackuswb ymm2, ymm2, ymm3
    vpackuswb ymm4, ymm4, ymm5
    vpackuswb ymm6, ymm6, ymm7

    vpermq    ymm0, ymm0, 0xD8
    vpermq    ymm2, ymm2, 0xD8
    vpermq    ymm4, ymm4, 0xD8
    vpermq    ymm6, ymm6, 0xD8

    ; Keep RGB, merge original Alpha
    vpand     ymm0, ymm0, ymm13
    vpand     ymm2, ymm2, ymm13
    vpand     ymm4, ymm4, ymm13
    vpand     ymm6, ymm6, ymm13

    vmovdqu   ymm8,  [rbx + rcx*4 + 0]
    vmovdqu   ymm9,  [rbx + rcx*4 + 32]
    vmovdqu   ymm10, [rbx + rcx*4 + 64]
    vmovdqu   ymm11, [rbx + rcx*4 + 96]

    vpand     ymm8,  ymm8,  ymm12
    vpand     ymm9,  ymm9,  ymm12
    vpand     ymm10, ymm10, ymm12
    vpand     ymm11, ymm11, ymm12

    vpor      ymm0, ymm0, ymm8
    vpor      ymm2, ymm2, ymm9
    vpor      ymm4, ymm4, ymm10
    vpor      ymm6, ymm6, ymm11

    vmovdqu   [r11 + rcx*4 + 0],  ymm0
    vmovdqu   [r11 + rcx*4 + 32], ymm2
    vmovdqu   [r11 + rcx*4 + 64], ymm4
    vmovdqu   [r11 + rcx*4 + 96], ymm6

    add     rcx, 32
    jmp     .v_vec32_loop

.v_vec8_check:
    lea     rax, [r13 - 8]
.v_vec8_loop:
    cmp     rcx, rax
    jg      .v_scalar_tail

    vmovdqa   ymm0, [r8  + rcx*8 + 0]
    vmovdqa   ymm1, [r8  + rcx*8 + 32]
    vpaddw    ymm0, ymm0, [r9  + rcx*8 + 0]
    vpaddw    ymm1, ymm1, [r9  + rcx*8 + 32]
    vpaddw    ymm0, ymm0, [r10 + rcx*8 + 0]
    vpaddw    ymm1, ymm1, [r10 + rcx*8 + 32]

    vpmulhuw  ymm0, ymm0, ymm14
    vpmulhuw  ymm1, ymm1, ymm14
    vpackuswb ymm0, ymm0, ymm1
    vpermq    ymm0, ymm0, 0xD8
    vpand     ymm0, ymm0, ymm13

    vmovdqu   ymm2, [rbx + rcx*4]
    vpand     ymm2, ymm2, ymm12
    vpor      ymm0, ymm0, ymm2
    vmovdqu   [r11 + rcx*4], ymm0

    add     rcx, 8
    jmp     .v_vec8_loop

.v_scalar_tail:
    cmp     rcx, r13
    jge     .v_next_row

    ; R
    movzx   eax, word [r8  + rcx*8 + 0]
    movzx   edx, word [r9  + rcx*8 + 0]
    add     eax, edx
    movzx   edx, word [r10 + rcx*8 + 0]
    add     eax, edx
    imul    eax, 7282
    shr     eax, 16
    mov     byte [r11 + rcx*4 + 0], al

    ; G
    movzx   eax, word [r8  + rcx*8 + 2]
    movzx   edx, word [r9  + rcx*8 + 2]
    add     eax, edx
    movzx   edx, word [r10 + rcx*8 + 2]
    add     eax, edx
    imul    eax, 7282
    shr     eax, 16
    mov     byte [r11 + rcx*4 + 1], al

    ; B
    movzx   eax, word [r8  + rcx*8 + 4]
    movzx   edx, word [r9  + rcx*8 + 4]
    add     eax, edx
    movzx   edx, word [r10 + rcx*8 + 4]
    add     eax, edx
    imul    eax, 7282
    shr     eax, 16
    mov     byte [r11 + rcx*4 + 2], al

    ; A
    mov     al, byte [rbx + rcx*4 + 3]
    mov     byte [r11 + rcx*4 + 3], al

    inc     rcx
    jmp     .v_scalar_tail

.v_next_row:
    add     r8,  512
    add     r9,  512
    add     r10, 512
    add     rbx, r14
    add     r11, r14
    inc     r15
    jmp     .v_row_loop

.next_tx:
    add     qword [rsp + 33840], 64
    jmp     .tx_loop

.next_ty:
    add     qword [rsp + 33832], 64
    jmp     .ty_loop

    ; =========================================================================
    ; BORDER PASS: Copy outer 1-pixel border from src -> dst
    ; =========================================================================
.borders:
    mov     r12, [rsp + 33792]  ; width
    mov     r13, [rsp + 33800]  ; height
    mov     r14, [rsp + 33808]  ; stride
    mov     r10, [rsp + 33816]  ; src_base
    mov     r11, [rsp + 33824]  ; dst_base

    mov     rax, r13
    dec     rax
    imul    rax, r14
    lea     r8,  [r10 + rax]
    lea     r9,  [r11 + rax]

    xor     rcx, rcx
.border_horiz:
    cmp     rcx, r12
    jge     .border_vert_init

    mov     eax, [r10 + rcx*4]
    mov     [r11 + rcx*4], eax
    mov     eax, [r8  + rcx*4]
    mov     [r9  + rcx*4], eax

    inc     rcx
    jmp     .border_horiz

.border_vert_init:
    mov     rcx, 1
    lea     rdx, [r13 - 1]
    lea     rsi, [r12 - 1]
    shl     rsi, 2

.border_vert:
    cmp     rcx, rdx
    jge     .done

    mov     rax, rcx
    imul    rax, r14
    mov     ebx, [r10 + rax]
    mov     [r11 + rax], ebx
    add     rax, rsi
    mov     ebx, [r10 + rax]
    mov     [r11 + rax], ebx

    inc     rcx
    jmp     .border_vert

.copy_all:
    mov     r12, [rsp + 33792]
    mov     r13, [rsp + 33800]
    mov     r14, [rsp + 33808]
    mov     r10, [rsp + 33816]
    mov     r11, [rsp + 33824]
    xor     r15, r15
.ca_row:
    cmp     r15, r13
    jge     .done
    xor     rcx, rcx
.ca_col:
    cmp     rcx, r12
    jge     .ca_next
    mov     eax, [r10 + rcx*4]
    mov     [r11 + rcx*4], eax
    inc     rcx
    jmp     .ca_col
.ca_next:
    add     r10, r14
    add     r11, r14
    inc     r15
    jmp     .ca_row

.done:
    vzeroupper
    mov     rax, [rsp + 33792]
    imul    rax, [rsp + 33800]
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
