#ifndef TASK_H
#define TASK_H

#include <stdint.h>
#include "../common.h"

#define MAX_TASKS 16
#define TASK_STACK_SIZE 65536 // 64 KB стека на задачу
#define USER_VADDR_BASE 0x40000000ULL
#define USER_VADDR_SIZE (20ULL * 1024 * 1024)
#define USER_PT_COUNT (USER_VADDR_SIZE / (2ULL * 1024 * 1024))
#define USER_STACK_SIZE (64 * 1024)

typedef enum {
    TASK_STATE_FREE = 0,
    TASK_STATE_READY,
    TASK_STATE_RUNNING,
    TASK_STATE_DEAD
} task_state_t;

// Контекст регистров x86_64, сохраняемый при переключении
typedef struct {
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t rbp;
    uint64_t rbx;
    uint64_t rflags;
    uint64_t rip;
} cpu_context_t;

typedef struct task {
    int id;
    task_state_t state;
    uint64_t rsp;                           // Указатель стека задачи
    uint64_t cr3;
    uint64_t user_rsp;
    uint64_t entry;
    uint64_t kernel_rsp0;
    int parent_id;
    uint8_t blocked;
    uint8_t kernel_stack[TASK_STACK_SIZE] __attribute__((aligned(16)));
    uint8_t* app_pages;
    uint8_t stack[TASK_STACK_SIZE] __attribute__((aligned(16)));
    char name[32];
} task_t;

void task_init(void);
int task_create_user(uint64_t entry, uint64_t cr3, uint8_t* app_pages, const char* name,
                     uint64_t user_rsp, int argc, uint64_t argv);
int task_find_free_user_slot(void);
uint64_t task_create_address_space(int task_id, uint8_t* app_pages);
void task_protect_user_range(int task_id, uint64_t vaddr, uint64_t size, int writable, int executable);
void tss_set_rsp0(uint64_t rsp0);
void task_exit(void);
void schedule(void);
task_t* task_get_current(void);
int task_get_processes(struct might_process_info* processes, int capacity);
int task_kill_user(int task_id);
void task_block_current(void);
void task_unblock_user(int task_id);

extern void cpu_context_switch(uint64_t* old_rsp, uint64_t new_rsp);

#endif
