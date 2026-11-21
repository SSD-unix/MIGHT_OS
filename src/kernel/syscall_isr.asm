[BITS 64]
global isr80_handler
extern syscall_dispatcher

isr80_handler:
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    mov r12, rsp
    and rsp, -16

    mov rdi, [r12 + 112]
    mov rsi, [r12 + 72]
    mov rdx, [r12 + 80]
    mov rcx, [r12 + 88]
    mov r8,  [r12 + 40]
    mov r9,  [r12 + 56]
    call syscall_dispatcher

    mov [r12 + 112], rax
    mov rsp, r12

    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax
    iretq
