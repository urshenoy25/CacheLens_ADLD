; gray_naive.asm - Scalar pixel-by-pixel grayscale kernel (System V AMD64 ABI)
; uint64_t gray_naive(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
;   rdi = src, rsi = dst, edx = width, ecx = height, r8d = stride
;   Formula: Y = (77*R + 150*G + 29*B) >> 8, Alpha preserved.
;   Row-order scalar traversal to isolate ILP/SIMD gains in gray_simd.asm
;   (cache miss rates stay comparable between gray_naive and gray_simd).

bits 64
default rel

section .text

global gray_naive
gray_naive:
    push    rbp
    mov     rbp, rsp
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 8              ; Maintain 16-byte stack alignment

    test    edx, edx
    jle     .invalid
    test    ecx, ecx
    jle     .invalid

    mov     r10, rdi            ; r10 = current src row pointer
    mov     r11, rsi            ; r11 = current dst row pointer
    movsxd  r12, edx            ; r12 = width (pixels)
    movsxd  r13, ecx            ; r13 = height (rows)
    movsxd  r14, r8d            ; r14 = stride (bytes)

    xor     r15, r15            ; r15 = y = 0

.row_loop:
    cmp     r15, r13
    jge     .done_rows

    xor     rcx, rcx            ; rcx = x = 0

.col_loop:
    cmp     rcx, r12
    jge     .next_row

    ; Base + index * scale + displacement addressing mode
    movzx   eax, byte [r10 + rcx*4 + 0]     ; R
    imul    eax, 77
    movzx   ebx, byte [r10 + rcx*4 + 1]     ; G
    imul    ebx, 150
    add     eax, ebx
    movzx   ebx, byte [r10 + rcx*4 + 2]     ; B
    imul    ebx, 29
    add     eax, ebx
    shr     eax, 8                          ; Y = (77R + 150G + 29B) >> 8

    mov     byte [r11 + rcx*4 + 0], al
    mov     byte [r11 + rcx*4 + 1], al
    mov     byte [r11 + rcx*4 + 2], al
    mov     bl,  byte [r10 + rcx*4 + 3]     ; Preserve Alpha
    mov     byte [r11 + rcx*4 + 3], bl

    inc     rcx
    jmp     .col_loop

.next_row:
    add     r10, r14
    add     r11, r14
    inc     r15
    jmp     .row_loop

.done_rows:
    mov     rax, r12
    imul    rax, r13            ; Return processed pixel count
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
