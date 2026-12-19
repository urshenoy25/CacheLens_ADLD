; sobel_naive.asm - Column-major scalar 3x3 Sobel edge detection kernel (System V AMD64 ABI)
; uint64_t sobel_naive(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
;   rdi = src, rsi = dst, edx = width, ecx = height, r8d = stride
;   Outer loop: x (columns), Inner loop: y (rows) -> strided memory access that thrashes cache.
;   Border pixels (x==0 || x==width-1 || y==0 || y==height-1) get [0, 0, 0, A].
;   Interior pixels: Gx, Gy on luminance L=(77R+150G+29B)>>8; mag = min(255, |Gx|+|Gy|).

bits 64
default rel

section .text

; Compute luminance at [%1 + %2] into eax; clobbers edx
%macro LUMA_AT 2
    movzx   eax, byte [%1 + %2 + 0]
    imul    eax, 77
    movzx   edx, byte [%1 + %2 + 1]
    imul    edx, 150
    add     eax, edx
    movzx   edx, byte [%1 + %2 + 2]
    imul    edx, 29
    add     eax, edx
    shr     eax, 8
%endmacro

global sobel_naive
sobel_naive:
    push    rbp
    mov     rbp, rsp
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 40             ; Local vars + 16-byte stack alignment
                                ; [rbp-48]=width, [rbp-56]=height,
                                ; [rbp-64]=src_base, [rbp-72]=dst_base

    test    edx, edx
    jle     .invalid
    test    ecx, ecx
    jle     .invalid

    movsxd  rax, edx
    mov     [rbp - 48], rax     ; width
    movsxd  rax, ecx
    mov     [rbp - 56], rax     ; height
    mov     [rbp - 64], rdi     ; src_base
    mov     [rbp - 72], rsi     ; dst_base
    movsxd  r14, r8d            ; r14 = stride (bytes)

    xor     r12, r12            ; r12 = x = 0

.col_loop:
    cmp     r12, [rbp - 48]
    jge     .done

    ; r10 = src + x*4, r11 = dst + x*4
    mov     rax, r12
    shl     rax, 2
    mov     r10, [rbp - 64]
    add     r10, rax
    mov     r11, [rbp - 72]
    add     r11, rax

    xor     r13, r13            ; r13 = y = 0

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

    xor     ebx, ebx            ; ebx = Gx = 0
    xor     r15d, r15d          ; r15d = Gy = 0

    ; p00: Gx -= p00, Gy -= p00
    LUMA_AT r8, -4
    sub     ebx, eax
    sub     r15d, eax

    ; p01: Gy -= 2*p01
    LUMA_AT r8, 0
    shl     eax, 1
    sub     r15d, eax

    ; p02: Gx += p02, Gy -= p02
    LUMA_AT r8, 4
    add     ebx, eax
    sub     r15d, eax

    ; p10: Gx -= 2*p10
    LUMA_AT r10, -4
    shl     eax, 1
    sub     ebx, eax

    ; p12: Gx += 2*p12
    LUMA_AT r10, 4
    shl     eax, 1
    add     ebx, eax

    ; p20: Gx -= p20, Gy += p20
    LUMA_AT r9, -4
    sub     ebx, eax
    add     r15d, eax

    ; p21: Gy += 2*p21
    LUMA_AT r9, 0
    shl     eax, 1
    add     r15d, eax

    ; p22: Gx += p22, Gy += p22
    LUMA_AT r9, 4
    add     ebx, eax
    add     r15d, eax

    ; |Gx|
    mov     eax, ebx
    cdq
    xor     eax, edx
    sub     eax, edx
    mov     ecx, eax

    ; |Gy|
    mov     eax, r15d
    cdq
    xor     eax, edx
    sub     eax, edx
    add     eax, ecx            ; mag = |Gx| + |Gy|

    ; Clamp to 255
    cmp     eax, 255
    mov     edx, 255
    cmovg   eax, edx

    ; Pack [mag, mag, mag, A]
    mov     byte [r11 + 0], al
    mov     byte [r11 + 1], al
    mov     byte [r11 + 2], al
    mov     dl,  byte [r10 + 3]
    mov     byte [r11 + 3], dl
    jmp     .next_row

.border_px:
    mov     byte [r11 + 0], 0
    mov     byte [r11 + 1], 0
    mov     byte [r11 + 2], 0
    mov     dl,  byte [r10 + 3]
    mov     byte [r11 + 3], dl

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
