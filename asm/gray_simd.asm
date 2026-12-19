; gray_simd.asm - 4x unrolled AVX2 grayscale kernel (System V AMD64 ABI)
; uint64_t gray_simd(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
;   rdi = src, rsi = dst, edx = width, ecx = height, r8d = stride
;   Processes 32 RGBA pixels (128 bytes = 2 cache lines) per unrolled iteration
;   across 4 independent YMM register chains for maximum ILP on Core Ultra 9 285H.

bits 64
default rel

section .rodata
align 32
gray_weights:
    times 4 dw 77, 150, 29, 0
gray_shuf_mask:
    times 2 db 0, 0, 0, 0x80, 4, 4, 4, 0x80, 8, 8, 8, 0x80, 12, 12, 12, 0x80
gray_alpha_mask:
    times 8 dd 0xFF000000

section .text

global gray_simd
gray_simd:
    push    rbp
    mov     rbp, rsp
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 8

    test    edx, edx
    jle     .invalid
    test    ecx, ecx
    jle     .invalid

    mov     r10, rdi            ; src row ptr
    mov     r11, rsi            ; dst row ptr
    movsxd  r12, edx            ; width
    movsxd  r13, ecx            ; height
    movsxd  r14, r8d            ; stride

    ; Preload SIMD constants (RIP-relative addressing)
    vpxor   ymm15, ymm15, ymm15
    vmovdqa ymm14, [rel gray_weights]
    vmovdqa ymm13, [rel gray_shuf_mask]
    vmovdqa ymm12, [rel gray_alpha_mask]

    xor     r15, r15            ; y = 0

.row_loop:
    cmp     r15, r13
    jge     .done_rows

    xor     rcx, rcx            ; x = 0

    ; 4x unrolled AVX2 loop: 32 pixels (128 bytes) per iteration
    lea     rax, [r12 - 32]
.vec32_loop:
    cmp     rcx, rax
    jg      .vec8_check

    ; Load 4 independent 32-byte vectors (8 pixels each)
    vmovdqu ymm0, [r10 + rcx*4 + 0]
    vmovdqu ymm3, [r10 + rcx*4 + 32]
    vmovdqu ymm6, [r10 + rcx*4 + 64]
    vmovdqu ymm9, [r10 + rcx*4 + 96]

    ; Unpack uint8 -> uint16 (low/high per vector)
    vpunpcklbw ymm1, ymm0, ymm15
    vpunpckhbw ymm2, ymm0, ymm15
    vpunpcklbw ymm4, ymm3, ymm15
    vpunpckhbw ymm5, ymm3, ymm15
    vpunpcklbw ymm7, ymm6, ymm15
    vpunpckhbw ymm8, ymm6, ymm15
    vpunpcklbw ymm10, ymm9, ymm15
    vpunpckhbw ymm11, ymm9, ymm15

    ; Multiply-add: (77*R + 150*G) and (29*B + 0*A)
    vpmaddwd ymm1, ymm1, ymm14
    vpmaddwd ymm2, ymm2, ymm14
    vpmaddwd ymm4, ymm4, ymm14
    vpmaddwd ymm5, ymm5, ymm14
    vpmaddwd ymm7, ymm7, ymm14
    vpmaddwd ymm8, ymm8, ymm14
    vpmaddwd ymm10, ymm10, ymm14
    vpmaddwd ymm11, ymm11, ymm14

    ; Horizontal pair add -> 8 pixel sums per YMM in linear order
    vphaddd ymm1, ymm1, ymm2
    vphaddd ymm4, ymm4, ymm5
    vphaddd ymm7, ymm7, ymm8
    vphaddd ymm10, ymm10, ymm11

    ; Divide by 256 (>> 8)
    vpsrld  ymm1, ymm1, 8
    vpsrld  ymm4, ymm4, 8
    vpsrld  ymm7, ymm7, 8
    vpsrld  ymm10, ymm10, 8

    ; Replicate Y into R, G, B bytes and zero Alpha slot
    vpshufb ymm1, ymm1, ymm13
    vpshufb ymm4, ymm4, ymm13
    vpshufb ymm7, ymm7, ymm13
    vpshufb ymm10, ymm10, ymm13

    ; Extract original Alpha and merge
    vpand   ymm0, ymm0, ymm12
    vpand   ymm3, ymm3, ymm12
    vpand   ymm6, ymm6, ymm12
    vpand   ymm9, ymm9, ymm12

    vpor    ymm1, ymm1, ymm0
    vpor    ymm4, ymm4, ymm3
    vpor    ymm7, ymm7, ymm6
    vpor    ymm10, ymm10, ymm9

    ; Store 128 bytes
    vmovdqu [r11 + rcx*4 + 0], ymm1
    vmovdqu [r11 + rcx*4 + 32], ymm4
    vmovdqu [r11 + rcx*4 + 64], ymm7
    vmovdqu [r11 + rcx*4 + 96], ymm10

    add     rcx, 32
    jmp     .vec32_loop

.vec8_check:
    lea     rax, [r12 - 8]
.vec8_loop:
    cmp     rcx, rax
    jg      .scalar_tail

    vmovdqu    ymm0, [r10 + rcx*4]
    vpunpcklbw ymm1, ymm0, ymm15
    vpunpckhbw ymm2, ymm0, ymm15
    vpmaddwd   ymm1, ymm1, ymm14
    vpmaddwd   ymm2, ymm2, ymm14
    vphaddd    ymm1, ymm1, ymm2
    vpsrld     ymm1, ymm1, 8
    vpshufb    ymm1, ymm1, ymm13
    vpand      ymm0, ymm0, ymm12
    vpor       ymm1, ymm1, ymm0
    vmovdqu    [r11 + rcx*4], ymm1

    add     rcx, 8
    jmp     .vec8_loop

.scalar_tail:
    cmp     rcx, r12
    jge     .next_row

    movzx   eax, byte [r10 + rcx*4 + 0]
    imul    eax, 77
    movzx   ebx, byte [r10 + rcx*4 + 1]
    imul    ebx, 150
    add     eax, ebx
    movzx   ebx, byte [r10 + rcx*4 + 2]
    imul    ebx, 29
    add     eax, ebx
    shr     eax, 8

    mov     byte [r11 + rcx*4 + 0], al
    mov     byte [r11 + rcx*4 + 1], al
    mov     byte [r11 + rcx*4 + 2], al
    mov     bl,  byte [r10 + rcx*4 + 3]
    mov     byte [r11 + rcx*4 + 3], bl

    inc     rcx
    jmp     .scalar_tail

.next_row:
    add     r10, r14
    add     r11, r14
    inc     r15
    jmp     .row_loop

.done_rows:
    vzeroupper                  ; Clear upper YMM state before returning to scalar/SSE C code
    mov     rax, r12
    imul    rax, r13
    jmp     .epilogue

.invalid:
    xor     rax, rax

.epilogue:
    add     rsp, 8
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    pop     rbp
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
