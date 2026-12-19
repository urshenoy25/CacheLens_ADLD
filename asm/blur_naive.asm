; blur_naive.asm - Column-major scalar 3x3 Box Blur kernel (System V AMD64 ABI)
; uint64_t blur_naive(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
;   rdi = src, rsi = dst, edx = width, ecx = height, r8d = stride
;   Outer loop: x (columns), Inner loop: y (rows) -> strided memory access.
;   Border pixels copy src -> dst. Interior pixels average 3x3 RGB (/9), preserve Alpha.

bits 64
default rel

section .text

; Accumulate R(ebx), G(r15d), B(edi) from pixel [%1 + %2]
%macro ADD_RGB_AT 2
    movzx   eax, byte [%1 + %2 + 0]
    add     ebx, eax
    movzx   eax, byte [%1 + %2 + 1]
    add     r15d, eax
    movzx   eax, byte [%1 + %2 + 2]
    add     edi, eax
%endmacro

global blur_naive
blur_naive:
    push    rbp
    mov     rbp, rsp
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 40             ; [rbp-48]=width, [rbp-56]=height,
                                ; [rbp-64]=src_base, [rbp-72]=dst_base

    test    edx, edx
    jle     .invalid
    test    ecx, ecx
    jle     .invalid

    movsxd  rax, edx
    mov     [rbp - 48], rax
    movsxd  rax, ecx
    mov     [rbp - 56], rax
    mov     [rbp - 64], rdi
    mov     [rbp - 72], rsi
    movsxd  r14, r8d            ; r14 = stride

    xor     r12, r12            ; x = 0

.col_loop:
    cmp     r12, [rbp - 48]
    jge     .done

    mov     rax, r12
    shl     rax, 2
    mov     r10, [rbp - 64]
    add     r10, rax
    mov     r11, [rbp - 72]
    add     r11, rax

    xor     r13, r13            ; y = 0

.row_loop:
    cmp     r13, [rbp - 56]
    jge     .next_col

    ; Check 1-pixel border
    test    r12, r12
    jz      .border_px
    mov     rax, [rbp - 48]
    dec     rax
    cmp     r12, rax
    je      .border_px

    test    r13, r13
    jz      .border_px
    mov     rax, [rbp - 56]
    dec     rax
    cmp     r13, rax
    je      .border_px

    ; Interior pixel: r8 = row y-1, r10 = row y, r9 = row y+1
    mov     r8, r10
    sub     r8, r14
    mov     r9, r10
    add     r9, r14

    xor     ebx, ebx            ; sumR
    xor     r15d, r15d          ; sumG
    xor     edi, edi            ; sumB

    ADD_RGB_AT r8,  -4
    ADD_RGB_AT r8,   0
    ADD_RGB_AT r8,   4
    ADD_RGB_AT r10, -4
    ADD_RGB_AT r10,  0
    ADD_RGB_AT r10,  4
    ADD_RGB_AT r9,  -4
    ADD_RGB_AT r9,   0
    ADD_RGB_AT r9,   4

    mov     ecx, 9

    mov     eax, ebx
    xor     edx, edx
    div     ecx
    mov     byte [r11 + 0], al

    mov     eax, r15d
    xor     edx, edx
    div     ecx
    mov     byte [r11 + 1], al

    mov     eax, edi
    xor     edx, edx
    div     ecx
    mov     byte [r11 + 2], al

    mov     al,  byte [r10 + 3] ; Preserve center Alpha
    mov     byte [r11 + 3], al
    jmp     .next_row

.border_px:
    mov     eax, dword [r10]
    mov     dword [r11], eax

.next_row:
    add     r10, r14
    add     r11, r14
    inc     r13
    jmp     .row_loop

.next_col:
    inc     r12
    jmp     .col_loop

.done:
    mov     rax, [rbp - 48]
    imul    rax, [rbp - 56]
    jmp     .epilogue

.invalid:
    xor     rax, rax

.epilogue:
    add     rsp, 40
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    pop     rbp
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
