[BITS 64]
global _start
extern main

section .text
_start:
    ; System V ABI stack alignment
    push rbp
    mov rbp, rsp
    and rsp, -16

    call main

    ; Exit syscall with return value in RDI
    mov rdi, rax
    mov rax, 60      ; SYS_EXIT
    int 0x80

    mov rsp, rbp
    pop rbp
    ret

.halt:
    hlt
    jmp .halt
