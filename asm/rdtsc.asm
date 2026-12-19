; rdtsc.asm - Serialized cycle counter wrappers for x86-64 (System V AMD64 ABI)
; uint64_t rdtsc_start(void);
; uint64_t rdtscp_end(void);

bits 64
default rel

section .text

global rdtsc_start
rdtsc_start:
    lfence                  ; Serialize prior instructions before reading TSC
    rdtsc                   ; EDX:EAX = 64-bit timestamp counter
    shl     rdx, 32
    or      rax, rdx
    ret

global rdtscp_end
rdtscp_end:
    rdtscp                  ; Wait for all prior instructions to complete, read TSC
    shl     rdx, 32
    or      rax, rdx
    lfence                  ; Prevent subsequent instructions from executing early
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
