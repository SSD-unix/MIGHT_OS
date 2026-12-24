/* kernel/task.c - MIGHT OS Task Scheduler */
#include "task.h"

extern void task_trampoline_asm(void);
extern void gdt_load_tss(void* tss);
extern void kernel_input_task_exiting(int task_id, int parent_id);

#define PAGE_PRESENT (1ULL << 0)
#define PAGE_RW      (1ULL << 1)
#define PAGE_USER    (1ULL << 2)
#define PAGE_NX      (1ULL << 63)
#define PAGE_FLAGS   (PAGE_PRESENT | PAGE_RW | PAGE_USER)

struct tss64 {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} __attribute__((packed));

static struct tss64 kernel_tss __attribute__((aligned(16)));

#define ADDRESS_SPACE_COUNT MAX_TASKS
static uint64_t process_pml4[ADDRESS_SPACE_COUNT][512] __attribute__((aligned(4096)));
static uint64_t process_pdpt[ADDRESS_SPACE_COUNT][512] __attribute__((aligned(4096)));
static uint64_t process_pd[ADDRESS_SPACE_COUNT][512] __attribute__((aligned(4096)));
static uint64_t process_pt[ADDRESS_SPACE_COUNT][USER_PT_COUNT][512] __attribute__((aligned(4096)));
static uint8_t process_stack[ADDRESS_SPACE_COUNT][USER_STACK_SIZE] __attribute__((aligned(4096)));

static task_t tasks[MAX_TASKS];
static int current_task_idx = 0;

void task_init(void) {
    for (int i = 0; i < MAX_TASKS; i++) {
        tasks[i].state = TASK_STATE_FREE;
        tasks[i].id = i;
    }

    // Задача 0 — Ядро / Главный поток
    tasks[0].state = TASK_STATE_RUNNING;
    tasks[0].parent_id = -1;
    tasks[0].name[0] = 'K';
    tasks[0].name[1] = 'E';
    tasks[0].name[2] = 'R';
    tasks[0].name[3] = 'N';
    tasks[0].name[4] = 'E';
    tasks[0].name[5] = 'L';
    tasks[0].name[6] = '\0';
    __asm__ volatile ("mov %%cr3, %0" : "=r"(tasks[0].cr3));
    tasks[0].kernel_rsp0 = (uint64_t)&tasks[0].kernel_stack[TASK_STACK_SIZE];
    tasks[0].kernel_rsp0 &= ~0xFULL;
    kernel_tss.rsp0 = tasks[0].kernel_rsp0;
    gdt_load_tss(&kernel_tss);
    current_task_idx = 0;
}

task_t* task_get_current(void) {
    return &tasks[current_task_idx];
}

int task_get_processes(struct might_process_info* processes, int capacity) {
    if (!processes || capacity <= 0) return -1;

    int count = 0;
    for (int i = 0; i < MAX_TASKS && count < capacity; i++) {
        if (tasks[i].state != TASK_STATE_READY && tasks[i].state != TASK_STATE_RUNNING) continue;

        processes[count].pid = (uint32_t)tasks[i].id;
        processes[count].parent_pid = tasks[i].parent_id;
        processes[count].state = tasks[i].state == TASK_STATE_RUNNING ?
                                 MIGHT_TASK_RUNNING : MIGHT_TASK_READY;
        int name_index = 0;
        while (name_index < (int)sizeof(processes[count].name) - 1 &&
               tasks[i].name[name_index]) {
            processes[count].name[name_index] = tasks[i].name[name_index];
            name_index++;
        }
        processes[count].name[name_index] = '\0';
        count++;
    }
    return count;
}

int task_kill_user(int task_id) {
    if (task_id <= 0 || task_id >= MAX_TASKS || task_id == current_task_idx) return -1;

    task_t* task = &tasks[task_id];
    if (task->state != TASK_STATE_READY && task->state != TASK_STATE_RUNNING) return -1;
    int parent_id = task->parent_id;
    task->state = TASK_STATE_DEAD;
    task->blocked = 0;
    kernel_input_task_exiting(task->id, parent_id);
    return 0;
}

uint64_t task_create_address_space(int task_id, uint8_t* app_pages) {
    if (task_id <= 0 || task_id >= ADDRESS_SPACE_COUNT || !app_pages) return 0;
    int slot = task_id;
    uint64_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    uint64_t* kernel_pml4 = (uint64_t*)(cr3 & ~0xFFFULL);
    uint64_t* pml4 = process_pml4[slot];
    uint64_t* pdpt = process_pdpt[slot];
    uint64_t* pd = process_pd[slot];

    for (int i = 0; i < 512; i++) pml4[i] = kernel_pml4[i];
    pml4[0] = (uint64_t)(uintptr_t)pdpt | PAGE_FLAGS;

    uint64_t kernel_pdpt_phys = kernel_pml4[0] & ~0xFFFULL;
    uint64_t* kernel_pdpt = (uint64_t*)kernel_pdpt_phys;
    for (int i = 0; i < 512; i++) pdpt[i] = kernel_pdpt[i];
    pdpt[1] = (uint64_t)(uintptr_t)pd | PAGE_FLAGS;

    for (int i = 0; i < 512; i++) pd[i] = 0;
    for (int pt_index = 0; pt_index < USER_PT_COUNT; pt_index++) {
        uint64_t* pt = process_pt[slot][pt_index];
        for (int page = 0; page < 512; page++) {
            uint64_t phys = (uint64_t)(uintptr_t)(app_pages + (pt_index * 512 + page) * 4096);
            pt[page] = phys | PAGE_FLAGS | PAGE_NX;
        }
        pd[pt_index] = (uint64_t)(uintptr_t)pt | PAGE_FLAGS;
    }

    uint64_t* stack_pt = process_pt[slot][USER_PT_COUNT - 1];
    for (int i = 0; i < USER_STACK_SIZE; i++) process_stack[slot][i] = 0;
    for (int page = 0; page < USER_STACK_SIZE / 4096; page++) {
        stack_pt[512 - USER_STACK_SIZE / 4096 + page] =
            (uint64_t)(uintptr_t)&process_stack[slot][page * 4096] | PAGE_FLAGS | PAGE_NX;
    }

    return (uint64_t)(uintptr_t)pml4;
}

void task_protect_user_range(int task_id, uint64_t vaddr, uint64_t size, int writable, int executable) {
    if (task_id <= 0 || task_id >= ADDRESS_SPACE_COUNT || size == 0) return;

    uint64_t limit = USER_VADDR_BASE + USER_VADDR_SIZE - USER_STACK_SIZE;
    if (vaddr >= limit) return;

    uint64_t start = vaddr & ~0xFFFULL;
    if (start < USER_VADDR_BASE) start = USER_VADDR_BASE;

    uint64_t end = vaddr + size;
    if (end < vaddr || end > limit) end = limit;
    end = (end + 0xFFFULL) & ~0xFFFULL;
    if (end > limit) end = limit;

    uint64_t perm_flags = PAGE_PRESENT | PAGE_USER;
    if (writable) {
        perm_flags |= PAGE_RW | PAGE_NX; /* W^X: writable pages are never executable */
    } else if (!executable) {
        perm_flags |= PAGE_NX;
    }

    for (uint64_t addr = start; addr < end; addr += 4096) {
        uint64_t offset = addr - USER_VADDR_BASE;
        uint64_t page_idx = offset >> 12;
        uint64_t pt_index = page_idx >> 9;
        uint64_t pte_index = page_idx & 0x1FF;
        if (pt_index >= USER_PT_COUNT) break;

        uint64_t phys = process_pt[task_id][pt_index][pte_index] & ~0xFFF0000000000FFFULL;
        process_pt[task_id][pt_index][pte_index] = phys | perm_flags;
    }
}

void tss_set_rsp0(uint64_t rsp0) {
    kernel_tss.rsp0 = rsp0;
}

int task_find_free_user_slot(void) {
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_STATE_FREE || tasks[i].state == TASK_STATE_DEAD) {
            return i;
        }
    }
    return -1;
}

int task_create_user(uint64_t entry, uint64_t cr3, uint8_t* app_pages, const char* name,
                     uint64_t user_rsp, int argc, uint64_t argv) {
    int slot = task_find_free_user_slot();
    if (slot == -1 || !cr3 || !app_pages || !entry || user_rsp < USER_VADDR_BASE ||
        user_rsp >= USER_VADDR_BASE + USER_VADDR_SIZE) return -1;

    task_t* t = &tasks[slot];
    t->state = TASK_STATE_READY;
    t->blocked = 0;
    t->cr3 = cr3;
    t->entry = entry;
    t->app_pages = app_pages;
    t->parent_id = task_get_current()->id;
    t->user_rsp = user_rsp;
    t->kernel_rsp0 = (uint64_t)&t->kernel_stack[TASK_STACK_SIZE];
    t->kernel_rsp0 &= ~0xFULL;
    t->user_rsp &= ~0xFULL;

    int n = 0;
    if (name) {
        while (name[n] != '\0' && n < 31) {
            t->name[n] = name[n];
            n++;
        }
    }
    t->name[n] = '\0';

    uint64_t* sp = (uint64_t*)&t->stack[TASK_STACK_SIZE];
    sp = (uint64_t*)((uintptr_t)sp & ~0x0FULL);

    // Укладываем начальное состояние стека для cpu_context_switch
    *(--sp) = (uint64_t)task_trampoline_asm; // RIP после ret
    *(--sp) = 0x202;                         // RFLAGS (IF=1)
    *(--sp) = 0;                             // RBP
    *(--sp) = argv;                          // RBX -> user argv
    *(--sp) = (uint64_t)argc;                // R12 -> argc
    *(--sp) = cr3;                           // R13 -> CR3
    *(--sp) = t->user_rsp;                   // R14 -> user RSP
    *(--sp) = entry;                         // R15 -> user RIP

    t->rsp = (uint64_t)sp;
    return slot;
}

void task_exit(void) {
    int task_id = tasks[current_task_idx].id;
    int parent_id = tasks[current_task_idx].parent_id;
    tasks[current_task_idx].state = TASK_STATE_DEAD;
    tasks[current_task_idx].blocked = 0;
    kernel_input_task_exiting(task_id, parent_id);
    schedule();
    for (;;) __asm__ volatile ("hlt");
}

void task_block_current(void) {
    if (current_task_idx == 0) return;
    tasks[current_task_idx].blocked = 1;
    schedule();
}

void task_unblock_user(int task_id) {
    if (task_id <= 0 || task_id >= MAX_TASKS) return;
    if (tasks[task_id].state == TASK_STATE_READY ||
        tasks[task_id].state == TASK_STATE_RUNNING) {
        tasks[task_id].blocked = 0;
    }
}

void schedule(void) {
    int prev_idx = current_task_idx;
    int next_idx = (current_task_idx + 1) % MAX_TASKS;

    while (next_idx != current_task_idx) {
        if ((tasks[next_idx].state == TASK_STATE_READY ||
             tasks[next_idx].state == TASK_STATE_RUNNING) &&
            !tasks[next_idx].blocked) {
            break;
        }
        next_idx = (next_idx + 1) % MAX_TASKS;
    }

    if (next_idx == current_task_idx &&
        (tasks[current_task_idx].state != TASK_STATE_RUNNING ||
         tasks[current_task_idx].blocked)) {
        next_idx = 0;
    }

    if (next_idx == prev_idx) return;

    if (tasks[prev_idx].state == TASK_STATE_RUNNING) {
        tasks[prev_idx].state = TASK_STATE_READY;
    }

    current_task_idx = next_idx;
    tasks[current_task_idx].state = TASK_STATE_RUNNING;
    tss_set_rsp0(tasks[current_task_idx].kernel_rsp0 ? tasks[current_task_idx].kernel_rsp0 : (uint64_t)&tasks[0].kernel_stack[TASK_STACK_SIZE]);

    __asm__ volatile ("mov %%cr3, %0" : "=r"(tasks[prev_idx].cr3));
    __asm__ volatile ("mov %0, %%cr3" : : "r"(tasks[next_idx].cr3) : "memory");
    cpu_context_switch(&tasks[prev_idx].rsp, tasks[next_idx].rsp);
}
