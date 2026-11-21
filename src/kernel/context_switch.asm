[BITS 64]
global cpu_context_switch
global task_trampoline_asm
extern task_exit

; void cpu_context_switch(uint64_t* old_rsp [RDI], uint64_t new_rsp [RSI])
cpu_context_switch:
    pushfq
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15

    mov [rdi], rsp
    mov rsp, rsi

    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    popfq

    ret

task_trampoline_asm:
    mov rdi, r12
    mov rsi, rbx
    mov cr3, r13
    push qword 0x1B
    push r14
    pushfq
    push qword 0x23
    push r15
    iretq
.halt_loop:
    hlt
    jmp .halt_loop
