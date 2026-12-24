/* kernel/kernel.c - MIGHT OS Kernel Core (UEFI GOP & Multiboot2 Direct LFB) */
#include "../common.h"
#include "../drivers/lowlevel_io.h"
#include "../drivers/pit.h"
#include "../drivers/idt.h"
#include "../drivers/e1000.h"
#include "fs.h"
#include "utils.h"
#include "task.h"
#include "klog.h"
#include "../drivers/usb_mouse.h"
#include "../common_net.h"
#include "elf_loader.h"

#include <emmintrin.h> // SSE2 intrinsics для копирования кадров

#define COM1_PORT 0x3F8

#define FB_MAX_WIDTH  1920
#define FB_MAX_HEIGHT 1080
/* network */
#define SYS_HTTP_GET      20

#define STDOUT_RING_SIZE 8192

struct kernel_input_event {
    uint32_t type;
    int32_t code;
    int32_t dx;
    int32_t dy;
    uint32_t buttons;
    uint32_t modifiers;
};

#define INPUT_EVENT_QUEUE_CAPACITY 128

struct input_event_queue {
    struct kernel_input_event events[INPUT_EVENT_QUEUE_CAPACITY];
    uint32_t head;
    uint32_t count;
};

struct kernel_mem_info {
    uint32_t total_mb;
    uint32_t used_mb;
    uint32_t free_mb;
};

struct multiboot_tag {
    uint32_t type;
    uint32_t size;
};

struct multiboot_tag_framebuffer {
    uint32_t type;
    uint32_t size;
    uint64_t framebuffer_addr;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint8_t  framebuffer_bpp;
    uint8_t  framebuffer_type;
    uint16_t reserved;
} __attribute__((packed));

struct multiboot_tag_framebuffer sys_fb;

/* Двойной буфер в RAM (выровнен по границе 4KB для эффективности страницы) */
static uint32_t backbuffer[FB_MAX_WIDTH * FB_MAX_HEIGHT] __attribute__((aligned(4096)));
static char stdout_ring[STDOUT_RING_SIZE];
static uint32_t stdout_head;
static uint32_t stdout_count;
static int input_owner_task_id;
static int window_manager_task_id;
static int display_owner_task_id;
static int display_previous_input_owner_id;
static int init_task_id = -1;
static struct input_event_queue keyboard_input_queue;
static struct input_event_queue mouse_input_queue;
static char wallpaper_path[48];
static int pending_desktop_request;
static int pending_terminal_clear;
static uint8_t mouse_packet[3];
static uint8_t mouse_packet_index;
static int mouse_irq_enabled;
static uint8_t keyboard_extended;
static uint8_t keyboard_shift;
static uint8_t keyboard_alt;
static uint8_t keyboard_ctrl;
static uint8_t keyboard_caps_lock;

#define NET_RPC_FREE 0
#define NET_RPC_QUEUED 1
#define NET_RPC_RUNNING 2
#define NET_RPC_COMPLETE 3
#define NET_FRAME_CAPACITY 2048

struct net_rpc_slot {
    uint32_t state;
    struct might_net_rpc request;
};

static struct net_rpc_slot net_rpc_slots[MAX_TASKS];
static uint8_t net_cleanup_pending[MAX_TASKS];
static uint8_t net_cleanup_inflight[MAX_TASKS];
static int network_service_task_id = -1;
static uint32_t next_net_request_id = 1;

static int user_range_valid(uint64_t address, uint64_t length) {
    if (address < USER_VADDR_BASE) return 0;
    uint64_t offset = address - USER_VADDR_BASE;
    return offset <= USER_VADDR_SIZE && length <= USER_VADDR_SIZE - offset;
}

static int copy_user_string(uint64_t source, char* destination, uint64_t capacity) {
    if (!source || !destination || !capacity) return 0;
    for (uint64_t i = 0; i < capacity; i++) {
        if (!user_range_valid(source + i, 1)) return 0;
        destination[i] = ((const char*)(uintptr_t)source)[i];
        if (!destination[i]) return 1;
    }
    return 0;
}

static int copy_user_sockaddr(uint64_t source, uint64_t length, struct sockaddr_in* address) {
    if (!source || length < sizeof(*address) ||
        !user_range_valid(source, sizeof(*address))) return 0;
    *address = *(const struct sockaddr_in*)(uintptr_t)source;
    return address->sin_family == 2;
}

static int network_rpc_call(struct might_net_rpc* request) {
    task_t* current = task_get_current();
    int owner = current->id;
    if (owner <= 0 || owner >= MAX_TASKS || network_service_task_id <= 0) return -1;
    struct net_rpc_slot* slot = &net_rpc_slots[owner];
    if (slot->state != NET_RPC_FREE) return -1;

    while (net_cleanup_pending[owner]) {
        if (network_service_task_id <= 0) return -1;
        task_block_current();
    }

    request->owner_task_id = (uint32_t)owner;
    request->request_id = next_net_request_id++;
    if (!request->request_id) request->request_id = next_net_request_id++;
    slot->request = *request;
    slot->state = NET_RPC_QUEUED;
    task_block_current();

    if (slot->state != NET_RPC_COMPLETE) {
        slot->state = NET_RPC_FREE;
        return -1;
    }
    *request = slot->request;
    int result = request->result;
    slot->state = NET_RPC_FREE;
    return result;
}

static void kernel_network_task_exiting(int task_id) {
    if (task_id <= 0 || task_id >= MAX_TASKS) return;

    if (network_service_task_id == task_id) {
        network_service_task_id = -1;
        for (int owner = 1; owner < MAX_TASKS; owner++) {
            if (net_rpc_slots[owner].state == NET_RPC_FREE) continue;
            net_rpc_slots[owner].request.result = -1;
            net_rpc_slots[owner].request.response_length = 0;
            net_rpc_slots[owner].state = NET_RPC_COMPLETE;
            task_unblock_user(owner);
        }
        for (int owner = 1; owner < MAX_TASKS; owner++) {
            net_cleanup_inflight[owner] = 0;
            net_cleanup_pending[owner] = 0;
            task_unblock_user(owner);
        }
        return;
    }

    net_rpc_slots[task_id].state = NET_RPC_FREE;
    net_cleanup_pending[task_id] = 1;
    net_cleanup_inflight[task_id] = 0;
}

static int network_service_is_current(void) {
    return network_service_task_id > 0 &&
           task_get_current()->id == network_service_task_id;
}

static void stdout_append(char value) {
    if (stdout_count == STDOUT_RING_SIZE) {
        stdout_head = (stdout_head + 1) % STDOUT_RING_SIZE;
        stdout_count--;
    }
    uint32_t tail = (stdout_head + stdout_count) % STDOUT_RING_SIZE;
    stdout_ring[tail] = value;
    stdout_count++;
}

static void set_input_modifiers(struct kernel_input_event* event) {
    event->modifiers = (keyboard_shift ? 0x01 : 0) |
                       (keyboard_alt ? 0x02 : 0) |
                       (keyboard_ctrl ? 0x04 : 0);
}

static int translate_keyboard_byte(uint8_t raw, struct kernel_input_event* event) {
    if (raw == 0xE0) {
        keyboard_extended = 1;
        return 0;
    }

    uint8_t extended = keyboard_extended;
    keyboard_extended = 0;
    uint8_t released = raw & 0x80;
    uint8_t code = raw & 0x7F;

    if (!extended && (code == 0x2A || code == 0x36)) {
        keyboard_shift = !released;
        return 0;
    }
    if (code == 0x38 && !extended) {
        keyboard_alt = !released;
        return 0;
    }
    if (code == 0x1D) {
        keyboard_ctrl = !released;
        return 0;
    }
    if (!extended && code == 0x3A && !released) {
        keyboard_caps_lock = !keyboard_caps_lock;
        return 0;
    }
    if (released) return 0;

    int32_t key = 0;
    if (extended) {
        switch (code) {
            case 0x4B: key = 0x104; break;
            case 0x4D: key = 0x105; break;
            case 0x48: key = 0x106; break;
            case 0x50: key = 0x107; break;
            case 0x49: key = 0x108; break;
            case 0x51: key = 0x109; break;
            default: return 0;
        }
    } else {
        switch (code) {
            case 0x0E: key = 0x100; break;
            case 0x1C: key = 0x101; break;
            case 0x0F: key = 0x102; break;
            case 0x01: key = 0x103; break;
            default:
                if (code > 0x39) return 0;
                char base = scancode_to_char[code];
                if (base >= 'a' && base <= 'z') {
                    key = (keyboard_shift ^ keyboard_caps_lock) ? base - ('a' - 'A') : base;
                } else {
                    key = keyboard_shift ? scancode_to_char_shift[code] : base;
                }
                break;
        }
    }

    event->type = 1;
    event->code = key;
    event->dx = 0;
    event->dy = 0;
    event->buttons = 0;
    set_input_modifiers(event);
    return 1;
}

static int translate_mouse_byte(uint8_t raw, struct kernel_input_event* event) {
    if (mouse_packet_index == 0 && !(raw & 0x08)) return 0;
    mouse_packet[mouse_packet_index++] = raw;
    if (mouse_packet_index != 3) return 0;
    mouse_packet_index = 0;

    uint8_t flags = mouse_packet[0];
    int32_t dx = (flags & 0x10) ? (int32_t)mouse_packet[1] - 256 : mouse_packet[1];
    int32_t dy = (flags & 0x20) ? (int32_t)mouse_packet[2] - 256 : mouse_packet[2];
    if (flags & 0x40) dx = (flags & 0x10) ? -255 : 255;
    if (flags & 0x80) dy = (flags & 0x20) ? -255 : 255;

    event->type = 2;
    event->code = 0;
    event->dx = dx;
    event->dy = -dy;
    event->buttons = flags & 0x07;
    set_input_modifiers(event);
    return 1;
}

static int poll_input_event(struct kernel_input_event* event) {
    uint8_t status = port_byte_in(0x64);
    if (!(status & 0x01)) return 0;
    if (mouse_irq_enabled && (status & 0x20)) return 0;
    event->type = 0;
    uint8_t data = port_byte_in(0x60);
    if (status & 0x20) translate_mouse_byte(data, event);
    else translate_keyboard_byte(data, event);
    return event->type ? 1 : 2;
}

static void enqueue_input_event(struct input_event_queue* queue,
                                const struct kernel_input_event* event) {
    if (event->type == 2 && queue->count > 0) {
        uint32_t last = (queue->head + queue->count - 1) % INPUT_EVENT_QUEUE_CAPACITY;
        if (queue->events[last].type == 2 &&
            queue->events[last].buttons == event->buttons &&
            queue->events[last].modifiers == event->modifiers) {
            queue->events[last].dx += event->dx;
            queue->events[last].dy += event->dy;
            return;
        }
    }
    if (queue->count == INPUT_EVENT_QUEUE_CAPACITY) {
        queue->head = (queue->head + 1) % INPUT_EVENT_QUEUE_CAPACITY;
        queue->count--;
    }
    uint32_t tail = (queue->head + queue->count) % INPUT_EVENT_QUEUE_CAPACITY;
    queue->events[tail] = *event;
    queue->count++;
}

static int dequeue_input_event(struct input_event_queue* queue,
                               struct kernel_input_event* event) {
    if (!queue->count) return 0;
    *event = queue->events[queue->head];
    queue->head = (queue->head + 1) % INPUT_EVENT_QUEUE_CAPACITY;
    queue->count--;
    return 1;
}

static void pump_input_events(void) {
    if (usb_mouse_available()) {
        int32_t dx = 0, dy = 0;
        uint8_t buttons = 0;
        while (usb_mouse_poll(&dx, &dy, &buttons)) {
            struct kernel_input_event ev = {0};
            ev.type = 2;
            ev.dx = dx;
            ev.dy = dy;
            ev.buttons = buttons;
            set_input_modifiers(&ev);
            enqueue_input_event(&mouse_input_queue, &ev);
        }
    }
    for (int i = 0; i < 64; i++) {
        struct kernel_input_event event = {0};
        if (!poll_input_event(&event)) break;
        if (event.type == 1) enqueue_input_event(&keyboard_input_queue, &event);
        else if (event.type == 2) enqueue_input_event(&mouse_input_queue, &event);
    }
}

void mouse_irq_handler(void) {
    for (int i = 0; i < 32; i++) {
        uint8_t status = port_byte_in(0x64);
        if (!(status & 0x01)) break;
        uint8_t data = port_byte_in(0x60);
        struct kernel_input_event event = {0};
        if (status & 0x20) {
            if (translate_mouse_byte(data, &event)) {
                enqueue_input_event(&mouse_input_queue, &event);
            }
        } else if (translate_keyboard_byte(data, &event)) {
            enqueue_input_event(&keyboard_input_queue, &event);
        }
    }
    port_byte_out(0xA0, 0x20);
    port_byte_out(0x20, 0x20);
}

static int ps2_wait_input_empty(void) {
    for (uint32_t i = 0; i < 100000; i++) {
        if (!(port_byte_in(0x64) & 0x02)) return 1;
    }
    return 0;
}

static int ps2_wait_output_full(void) {
    for (uint32_t i = 0; i < 100000; i++) {
        if (port_byte_in(0x64) & 0x01) return 1;
    }
    return 0;
}

static int ps2_send_mouse_command(uint8_t command) {
    if (!ps2_wait_input_empty()) return 0;
    port_byte_out(0x64, 0xD4);
    if (!ps2_wait_input_empty()) return 0;
    port_byte_out(0x60, command);
    if (!ps2_wait_output_full()) return 0;
    return port_byte_in(0x60) == 0xFA;
}

static int ps2_mouse_init(void) {
    if (!ps2_wait_input_empty()) return 0;
    port_byte_out(0x64, 0xA8);
    if (!ps2_wait_input_empty()) return 0;
    port_byte_out(0x64, 0x20);
    if (!ps2_wait_output_full()) return 0;
    uint8_t command = port_byte_in(0x60);
    command &= (uint8_t)~0x33;
    command |= 0x02;
    if (!ps2_wait_input_empty()) return 0;
    port_byte_out(0x64, 0x60);
    if (!ps2_wait_input_empty()) return 0;
    port_byte_out(0x60, command);
    if (!ps2_send_mouse_command(0xF6) ||
        !ps2_send_mouse_command(0xF3) ||
        !ps2_send_mouse_command(200) ||
        !ps2_send_mouse_command(0xF4)) return 0;

    mouse_irq_enabled = 1;
    usb_mouse_init();
    port_byte_out(0xA1, 0xEF);
    port_byte_out(0x21, 0xFA);
    return 1;
}

/* --- Последовательный порт (COM1) для вывода логов --- */
void serial_init(void) {
    port_byte_out(COM1_PORT + 1, 0x00);
    port_byte_out(COM1_PORT + 3, 0x80);
    port_byte_out(COM1_PORT + 0, 0x03);
    port_byte_out(COM1_PORT + 1, 0x00);
    port_byte_out(COM1_PORT + 3, 0x03);
    port_byte_out(COM1_PORT + 2, 0xC7);
    port_byte_out(COM1_PORT + 4, 0x0B);
}

static inline int is_transmit_empty(void) {
    return port_byte_in(COM1_PORT + 5) & 0x20;
}

void write_serial(char c) {
    while (is_transmit_empty() == 0);
    port_byte_out(COM1_PORT, c);
}

void serial_print(const char* str) {
    if (!str) return;
    klog_append(str);
    for (int i = 0; str[i] != '\0'; i++) {
        if (str[i] == '\n') write_serial('\r');
        write_serial(str[i]);
    }
}

void exception_dispatch(uint64_t vector, uint64_t rip, uint64_t error_code, uint64_t cr2, uint64_t user_rsp) {
    serial_print("\n[KERNEL FAULT] vector=");
    if (vector == 6) serial_print("#UD");
    else if (vector == 13) serial_print("#GP");
    else if (vector == 14) serial_print("#PF");
    else serial_print("?");

    serial_print(" RIP=");
    char hex[19] = "0x0000000000000000";
    static const char digits[] = "0123456789ABCDEF";
    for (int i = 0; i < 16; i++) {
        hex[17 - i] = digits[rip & 0xFULL];
        rip >>= 4;
    }
    serial_print(hex);

    serial_print(" CR2=");
    for (int i = 0; i < 16; i++) {
        hex[17 - i] = digits[cr2 & 0xFULL];
        cr2 >>= 4;
    }
    serial_print(hex);

    serial_print(" error=");
    for (int i = 0; i < 16; i++) {
        hex[17 - i] = digits[error_code & 0xFULL];
        error_code >>= 4;
    }
    serial_print(hex);
    serial_print(" user_rsp=");
    for (int i = 0; i < 16; i++) {
        hex[17 - i] = digits[user_rsp & 0xFULL];
        user_rsp >>= 4;
    }
    serial_print(hex);
    serial_print("\n");
}

/* --- Включение SSE в контрольном регистре CR4 --- */
void enable_sse(void) {
    uint64_t cr4;
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1 << 9) | (1 << 10); // Bit 9: OSFXSR, Bit 10: OSXMMEXCPT
    __asm__ volatile ("mov %0, %%cr4" :: "r"(cr4));
}

/* Оптимизированный перенос буфера из RAM в физическую VRAM (GOP Framebuffer) */
void flip_framebuffer(void) {
    if (!sys_fb.framebuffer_addr || !sys_fb.framebuffer_pitch) return;

    uint8_t *vram = (uint8_t*)(uintptr_t)sys_fb.framebuffer_addr;
    uint32_t w = sys_fb.framebuffer_width ? sys_fb.framebuffer_width : 1024;
    uint32_t h = sys_fb.framebuffer_height ? sys_fb.framebuffer_height : 768;
    uint32_t pitch = sys_fb.framebuffer_pitch;

    if (w > FB_MAX_WIDTH) w = FB_MAX_WIDTH;
    if (h > FB_MAX_HEIGHT) h = FB_MAX_HEIGHT;

    uint32_t row_bytes = w * 4;

    for (uint32_t y = 0; y < h; y++) {
        uint8_t *dst_row = vram + (y * pitch);
        uint8_t *src_row = (uint8_t*)&backbuffer[y * FB_MAX_WIDTH];

        size_t i = 0;
        /* SSE2 Векторная выгрузка без требования к 16-байтовому выравниванию VRAM */
        for (; i + 16 <= row_bytes; i += 16) {
            __m128i chunk = _mm_loadu_si128((__m128i*)(src_row + i));
            _mm_storeu_si128((__m128i*)(dst_row + i), chunk);
        }
        /* Оставшиеся пиксели строки */
        for (; i < row_bytes; i++) {
            dst_row[i] = src_row[i];
        }
    }
}

static void flip_framebuffer_region(const uint32_t* pixels, uint32_t x, uint32_t y,
                                   uint32_t width, uint32_t height) {
    if (!sys_fb.framebuffer_addr || !sys_fb.framebuffer_pitch) return;
    uint8_t* vram = (uint8_t*)(uintptr_t)sys_fb.framebuffer_addr;
    for (uint32_t row = 0; row < height; row++) {
        uint32_t* dst = (uint32_t*)(vram + (y + row) * sys_fb.framebuffer_pitch + x * 4);
        const uint32_t* src = pixels + row * width;
        for (uint32_t column = 0; column < width; column++) dst[column] = src[column];
    }
}

void kprint(const char* str) {
    serial_print(str);
}

void force_reset_terminal(void) {
    serial_print("\033[2J\033[H");
}

void kprint_int(int n) {
    if (n == 0) { kprint("0"); return; }
    char s[12]; int i = 0;
    while (n > 0) { s[i++] = (n % 10) + '0'; n /= 10; }
    s[i] = '\0';
    for (int j = 0; j < i / 2; j++) { char temp = s[j]; s[j] = s[i - j - 1]; s[i - j - 1] = temp; }
    kprint(s);
}

int get_ram_size_mb(void) {
    unsigned char low, high;
    port_byte_out(0x70, 0x30); low = port_byte_in(0x71);
    port_byte_out(0x70, 0x31); high = port_byte_in(0x71);
    return (((high << 8) | low) + 1024) / 1024;
}

static int input_event_to_char(const struct kernel_input_event* event) {
    if (event->type != 1) return 0;
    if (event->code == 0x100) return '\b';
    if (event->code == 0x101) return '\n';
    if (event->code >= 32 && event->code <= 126) return event->code;
    return 0;
}

void kernel_input_task_exiting(int task_id, int parent_id) {
    kernel_network_task_exiting(task_id);
    if (display_previous_input_owner_id == task_id) {
        display_previous_input_owner_id = parent_id;
    }
    if (display_owner_task_id == task_id) {
        display_owner_task_id = 0;
        input_owner_task_id = display_previous_input_owner_id > 0 ?
                              display_previous_input_owner_id : parent_id;
        display_previous_input_owner_id = 0;
        keyboard_input_queue.head = 0;
        keyboard_input_queue.count = 0;
        mouse_input_queue.head = 0;
        mouse_input_queue.count = 0;
    } else if (input_owner_task_id == task_id) {
        input_owner_task_id = parent_id;
        keyboard_input_queue.head = 0;
        keyboard_input_queue.count = 0;
    }
    if (window_manager_task_id == task_id) {
        window_manager_task_id = 0;
        mouse_input_queue.head = 0;
        mouse_input_queue.count = 0;
    }
    if (init_task_id == task_id) init_task_id = -1;
}

extern int execute_external_app(const char* filename, const char* arguments);
extern char __kernel_end;

uint64_t syscall_dispatcher(uint64_t sys_num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    if (sys_num == SYS_WRITE) {
        if (a3 > USER_VADDR_SIZE || !user_range_valid(a2, a3)) return (uint64_t)-1;
        const char* buf = (const char*)(uintptr_t)a2;
        for (uint64_t i = 0; i < a3; i++) {
            stdout_append(buf[i]);
            if (buf[i] == '\n') write_serial('\r');
            write_serial(buf[i]);
        }
        return 0;
    }
    else if (sys_num == SYS_READ_CHAR) {
        if (task_get_current()->id != input_owner_task_id) return 0;
        struct kernel_input_event event;
        while (dequeue_input_event(&keyboard_input_queue, &event)) {
            int character = input_event_to_char(&event);
            if (character) return (uint64_t)(unsigned char)character;
        }
        pump_input_events();
        while (dequeue_input_event(&keyboard_input_queue, &event)) {
            int character = input_event_to_char(&event);
            if (character) return (uint64_t)(unsigned char)character;
        }
        return 0;
    }
    else if (sys_num == SYS_CLEAR) {
        force_reset_terminal();
        stdout_head = 0;
        stdout_count = 0;
        pending_terminal_clear = 1;
        return 0;
    }
    else if (sys_num == SYS_GET_TERMINAL_CLEAR) {
        int requested = pending_terminal_clear;
        pending_terminal_clear = 0;
        return (uint64_t)requested;
    }
    else if (sys_num == SYS_READ_FILE) {
        char filename[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, filename, sizeof(filename)) || a2 < USER_VADDR_BASE) return (uint64_t)-1;
        uint64_t capacity = a3;
        if (!capacity) capacity = USER_VADDR_BASE + USER_VADDR_SIZE - a2;
        if (a4 > UINT32_MAX || !user_range_valid(a2, capacity)) return (uint64_t)-1;
        return (uint64_t)fs_read_file_range(filename, (char*)(uintptr_t)a2,
                                            (uint32_t)capacity, (uint32_t)a4);
    }
    else if (sys_num == SYS_WRITE_FILE) {
        char filename[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, filename, sizeof(filename))) return (uint64_t)-1;
        uint64_t size = a3;
        if (a4 > UINT32_MAX) return (uint64_t)-1;
        uint32_t flags = (uint32_t)a4;
        if (size > USER_VADDR_SIZE) return (uint64_t)-1;
        if (!size && !flags) {
            if (a2 < USER_VADDR_BASE || !user_range_valid(a2, 1)) return (uint64_t)-1;
            while (size < USER_VADDR_SIZE && user_range_valid(a2 + size, 1) &&
                   ((const char*)(uintptr_t)a2)[size]) size++;
            if (size == USER_VADDR_SIZE) return (uint64_t)-1;
            flags = MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE;
        }
        if (size && !user_range_valid(a2, size)) return (uint64_t)-1;
        return (uint64_t)fs_write_file_sized(filename, (const uint8_t*)(uintptr_t)a2,
                                             (uint32_t)size, flags);
    }
    else if (sys_num == SYS_LIST_FILES) {
        uint64_t bytes = a2 * sizeof(struct MightInode);
        if (a2 > 32 || !user_range_valid(a1, bytes)) return (uint64_t)-1;
        struct MightInode* out_entries = (struct MightInode*)a1;
        int max_entries = (int)a2;
        return (uint64_t)fs_get_entries(out_entries, max_entries);
    }
    else if (sys_num == SYS_LIST_DIRECTORY) {
        if (a3 > 32) return (uint64_t)-1;
        uint64_t bytes = a3 * sizeof(struct MightInode);
        char path[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, path, sizeof(path)) ||
            !user_range_valid(a2, bytes)) return (uint64_t)-1;
        return (uint64_t)fs_get_directory_entries(path, (struct MightInode*)(uintptr_t)a2,
                                                  (int)a3);
    }
    else if (sys_num == SYS_READ_STDOUT) {
        uint64_t capacity = a2;
        if (capacity > STDOUT_RING_SIZE) capacity = STDOUT_RING_SIZE;
        if (!user_range_valid(a1, capacity)) return (uint64_t)-1;
        char* buffer = (char*)(uintptr_t)a1;
        uint32_t count = (capacity < stdout_count) ? (uint32_t)capacity : stdout_count;
        for (uint32_t i = 0; i < count; i++) {
            buffer[i] = stdout_ring[stdout_head];
            stdout_head = (stdout_head + 1) % STDOUT_RING_SIZE;
        }
        stdout_count -= count;
        return count;
    }
    else if (sys_num == SYS_POLL_INPUT) {
        int current_task_id = task_get_current()->id;
        if (current_task_id != window_manager_task_id &&
            current_task_id != input_owner_task_id &&
            current_task_id != display_owner_task_id) return 0;
        if (!user_range_valid(a1, sizeof(struct kernel_input_event))) return (uint64_t)-1;
        pump_input_events();
        struct kernel_input_event* event = (struct kernel_input_event*)(uintptr_t)a1;
        if (display_owner_task_id) {
            if (current_task_id != display_owner_task_id) return 0;
            if (dequeue_input_event(&keyboard_input_queue, event) ||
                dequeue_input_event(&mouse_input_queue, event)) return 1;
            return 0;
        }
        if (current_task_id == window_manager_task_id &&
            dequeue_input_event(&mouse_input_queue, event)) return 1;
        if (current_task_id == input_owner_task_id &&
            dequeue_input_event(&keyboard_input_queue, event)) return 1;
        return 0;
    }
    else if (sys_num == SYS_DELETE_FILE) {
        char path[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, path, sizeof(path))) return (uint64_t)-1;
        return (uint64_t)fs_remove_path(path);
    }
    else if (sys_num == SYS_MKDIR) {
        char path[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, path, sizeof(path))) return (uint64_t)-1;
        return (uint64_t)fs_make_directory(path);
    }
    else if (sys_num == SYS_UNLINK) {
        char path[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, path, sizeof(path))) return (uint64_t)-1;
        return (uint64_t)fs_remove_path(path);
    }
    else if (sys_num == SYS_STAT) {
        char path[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, path, sizeof(path)) ||
            !user_range_valid(a2, sizeof(struct MightInode))) return (uint64_t)-1;
        return (uint64_t)fs_get_file_info(path, (struct MightInode*)(uintptr_t)a2);
    }
    else if (sys_num == SYS_RENAME) {
        char source[MIGHT_FS_MAX_PATH];
        char destination[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, source, sizeof(source)) ||
            !copy_user_string(a2, destination, sizeof(destination))) return (uint64_t)-1;
        return (uint64_t)fs_rename_path(source, destination);
    }
    else if (sys_num == SYS_SPAWN) {
        char bin_name[MIGHT_FS_MAX_PATH];
        char arguments[MIGHT_FS_MAX_PATH];
        if (!copy_user_string(a1, bin_name, sizeof(bin_name))) return (uint64_t)-1;
        if (a2 && !copy_user_string(a2, arguments, sizeof(arguments))) return (uint64_t)-1;
        return (uint64_t)execute_external_app(bin_name, a2 ? arguments : 0);
    }
    else if (sys_num == SYS_GET_TASKS) {
        int current_task_id = task_get_current()->id;
        if ((current_task_id != window_manager_task_id && current_task_id != init_task_id) || !a2 ||
            a2 > MAX_TASKS || a2 > UINT64_MAX / sizeof(struct might_process_info) ||
            !user_range_valid(a1, a2 * sizeof(struct might_process_info))) {
            return (uint64_t)-1;
        }
        struct might_process_info snapshot[MAX_TASKS];
        int count = task_get_processes(snapshot, MAX_TASKS);
        if (count < 0) return (uint64_t)-1;
        if ((uint64_t)count > a2) count = (int)a2;
        struct might_process_info* output = (struct might_process_info*)(uintptr_t)a1;
        for (int i = 0; i < count; i++) output[i] = snapshot[i];
        return (uint64_t)count;
    }
    else if (sys_num == SYS_KILL_TASK) {
        int current_task_id = task_get_current()->id;
        if (current_task_id != window_manager_task_id || a1 > INT32_MAX ||
            a1 == (uint64_t)window_manager_task_id || a1 == (uint64_t)init_task_id) {
            return (uint64_t)-1;
        }
        return (uint64_t)task_kill_user((int)a1);
    }
    else if (sys_num == SYS_SOCKET) {
        if (a1 > INT32_MAX || a2 > INT32_MAX || a3 > INT32_MAX) return (uint64_t)-1;
        struct might_net_rpc request = {
            .operation = MIGHT_NET_RPC_SOCKET,
            .domain = (int32_t)a1,
            .type = (int32_t)a2,
            .protocol = (int32_t)a3
        };
        return (uint64_t)network_rpc_call(&request);
    }
    else if (sys_num == SYS_BIND || sys_num == SYS_CONNECT) {
        struct sockaddr_in address;
        if (a1 > INT32_MAX ||
            !copy_user_sockaddr(a2, a3, &address)) return (uint64_t)-1;
        struct might_net_rpc request = {
            .operation = sys_num == SYS_BIND ? MIGHT_NET_RPC_BIND : MIGHT_NET_RPC_CONNECT,
            .fd = (int32_t)a1,
            .address = address.sin_addr.s_addr,
            .port = (uint16_t)((address.sin_port << 8) | (address.sin_port >> 8))
        };
        return (uint64_t)network_rpc_call(&request);
    }
    else if (sys_num == SYS_LISTEN) {
        if (a1 > INT32_MAX || a2 > INT32_MAX) return (uint64_t)-1;
        struct might_net_rpc request = {
            .operation = MIGHT_NET_RPC_LISTEN,
            .fd = (int32_t)a1,
            .backlog = (int32_t)a2
        };
        return (uint64_t)network_rpc_call(&request);
    }
    else if (sys_num == SYS_ACCEPT) {
        if (a1 > INT32_MAX) return (uint64_t)-1;
        if (!!a2 != !!a3 ||
            (a2 && (!user_range_valid(a2, sizeof(struct sockaddr_in)) ||
                    !user_range_valid(a3, sizeof(uint32_t)) ||
                    *(const uint32_t*)(uintptr_t)a3 < sizeof(struct sockaddr_in)))) {
            return (uint64_t)-1;
        }
        struct might_net_rpc request = {
            .operation = MIGHT_NET_RPC_ACCEPT,
            .fd = (int32_t)a1
        };
        int accepted = network_rpc_call(&request);
        if (accepted < 0) return (uint64_t)accepted;
        if (a2) {
            struct sockaddr_in remote = {0};
            remote.sin_family = 2;
            remote.sin_port = (uint16_t)((request.port << 8) | (request.port >> 8));
            remote.sin_addr.s_addr = request.address;
            *(struct sockaddr_in*)(uintptr_t)a2 = remote;
            *(uint32_t*)(uintptr_t)a3 = sizeof(remote);
        }
        return (uint64_t)accepted;
    }
    else if (sys_num == SYS_SEND || sys_num == SYS_RECV) {
        if (a1 > INT32_MAX || a3 > MIGHT_NET_RPC_DATA_CAPACITY || a4 != 0 ||
            (a3 && !user_range_valid(a2, a3))) return (uint64_t)-1;
        struct might_net_rpc request = {
            .operation = sys_num == SYS_SEND ? MIGHT_NET_RPC_SEND : MIGHT_NET_RPC_RECV,
            .fd = (int32_t)a1,
            .length = (uint32_t)a3
        };
        if (sys_num == SYS_SEND && a3) {
            const uint8_t* input = (const uint8_t*)(uintptr_t)a2;
            for (uint32_t i = 0; i < a3; i++) request.data[i] = input[i];
        }
        int result = network_rpc_call(&request);
        if (sys_num == SYS_RECV && result > 0) {
            if ((uint32_t)result > request.response_length ||
                !user_range_valid(a2, request.response_length)) return (uint64_t)-1;
            uint8_t* output = (uint8_t*)(uintptr_t)a2;
            for (uint32_t i = 0; i < request.response_length; i++) output[i] = request.data[i];
        }
        return (uint64_t)result;
    }
    else if (sys_num == SYS_SENDTO) {
        struct sockaddr_in address;
        if (a1 > INT32_MAX || a3 > MIGHT_NET_RPC_DATA_CAPACITY ||
            (a3 && !user_range_valid(a2, a3)) ||
            !copy_user_sockaddr(a4, a5, &address)) return (uint64_t)-1;
        struct might_net_rpc request = {
            .operation = MIGHT_NET_RPC_SENDTO,
            .fd = (int32_t)a1,
            .address = address.sin_addr.s_addr,
            .port = (uint16_t)((address.sin_port << 8) | (address.sin_port >> 8)),
            .length = (uint32_t)a3
        };
        const uint8_t* input = (const uint8_t*)(uintptr_t)a2;
        for (uint32_t i = 0; i < a3; i++) request.data[i] = input[i];
        return (uint64_t)network_rpc_call(&request);
    }
    else if (sys_num == SYS_RECVFROM) {
        if (a1 > INT32_MAX || a3 > MIGHT_NET_RPC_DATA_CAPACITY ||
            (a3 && !user_range_valid(a2, a3))) return (uint64_t)-1;
        if (a4) {
            if (!a5 || !user_range_valid(a4, sizeof(struct sockaddr_in)) ||
                !user_range_valid(a5, sizeof(uint32_t)) ||
                *(const uint32_t*)(uintptr_t)a5 < sizeof(struct sockaddr_in)) {
                return (uint64_t)-1;
            }
        }
        struct might_net_rpc request = {
            .operation = MIGHT_NET_RPC_RECVFROM,
            .fd = (int32_t)a1,
            .length = (uint32_t)a3
        };
        int received = network_rpc_call(&request);
        if (received < 0) return (uint64_t)received;
        if ((uint32_t)received > request.response_length ||
            !user_range_valid(a2, request.response_length)) return (uint64_t)-1;
        uint8_t* output = (uint8_t*)(uintptr_t)a2;
        for (uint32_t i = 0; i < request.response_length; i++) output[i] = request.data[i];
        if (a4) {
            struct sockaddr_in remote = {0};
            remote.sin_family = 2;
            remote.sin_port = (uint16_t)((request.port << 8) | (request.port >> 8));
            remote.sin_addr.s_addr = request.address;
            *(struct sockaddr_in*)(uintptr_t)a4 = remote;
            *(uint32_t*)(uintptr_t)a5 = sizeof(remote);
        }
        return (uint64_t)received;
    }
    else if (sys_num == SYS_CLOSE) {
        if (a1 > INT32_MAX) return (uint64_t)-1;
        struct might_net_rpc request = {
            .operation = MIGHT_NET_RPC_CLOSE,
            .fd = (int32_t)a1
        };
        return (uint64_t)network_rpc_call(&request);
    }
    else if (sys_num == SYS_DNS_LOOKUP) {
        char hostname[256];
        if (!a2 || !user_range_valid(a2, sizeof(uint32_t)) ||
            !copy_user_string(a1, hostname, sizeof(hostname))) return (uint64_t)-1;
        struct might_net_rpc request = {
            .operation = MIGHT_NET_RPC_DNS_LOOKUP
        };
        uint32_t length = 0;
        while (hostname[length] && length < sizeof(request.data) - 1) {
            request.data[length] = (uint8_t)hostname[length];
            length++;
        }
        request.data[length] = 0;
        request.length = length + 1;
        int result = network_rpc_call(&request);
        if (result == 0) *(uint32_t*)(uintptr_t)a2 = request.address;
        return (uint64_t)result;
    }
    else if (sys_num == SYS_NET_FRAME_SEND) {
        uint8_t frame[NET_FRAME_CAPACITY];
        if (!network_service_is_current() || !a2 || a2 > sizeof(frame) ||
            !user_range_valid(a1, a2)) return (uint64_t)-1;
        const uint8_t* input = (const uint8_t*)(uintptr_t)a1;
        for (uint64_t i = 0; i < a2; i++) frame[i] = input[i];
        return (uint64_t)e1000_send_packet(frame, (uint16_t)a2);
    }
    else if (sys_num == SYS_NET_FRAME_RECEIVE) {
        uint8_t frame[NET_FRAME_CAPACITY];
        uint16_t length = 0;
        if (!network_service_is_current() || !a2 || a2 > sizeof(frame) ||
            !user_range_valid(a1, a2)) return (uint64_t)-1;
        if (!e1000_poll_packet(frame, &length)) return 0;
        if (length > a2) return (uint64_t)-1;
        uint8_t* output = (uint8_t*)(uintptr_t)a1;
        for (uint16_t i = 0; i < length; i++) output[i] = frame[i];
        return (uint64_t)length;
    }
    else if (sys_num == SYS_NET_GET_MAC) {
        if (!network_service_is_current() || a2 < sizeof(my_mac) ||
            !user_range_valid(a1, sizeof(my_mac))) return (uint64_t)-1;
        uint8_t* output = (uint8_t*)(uintptr_t)a1;
        for (uint32_t i = 0; i < sizeof(my_mac); i++) output[i] = my_mac[i];
        return 0;
    }
    else if (sys_num == SYS_NET_RPC_GET) {
        if (!network_service_is_current() || a2 < sizeof(struct might_net_rpc) ||
            !user_range_valid(a1, sizeof(struct might_net_rpc))) {
            return (uint64_t)-1;
        }
        struct might_net_rpc request = {0};
        for (int owner = 1; owner < MAX_TASKS; owner++) {
            if (!net_cleanup_pending[owner] || net_cleanup_inflight[owner]) continue;
            request.operation = MIGHT_NET_RPC_CLEANUP_OWNER;
            request.owner_task_id = (uint32_t)owner;
            net_cleanup_inflight[owner] = 1;
            *(struct might_net_rpc*)(uintptr_t)a1 = request;
            return 1;
        }
        for (int owner = 1; owner < MAX_TASKS; owner++) {
            struct net_rpc_slot* slot = &net_rpc_slots[owner];
            if (slot->state != NET_RPC_QUEUED) continue;
            slot->state = NET_RPC_RUNNING;
            *(struct might_net_rpc*)(uintptr_t)a1 = slot->request;
            return 1;
        }
        return 0;
    }
    else if (sys_num == SYS_NET_RPC_COMPLETE) {
        if (!network_service_is_current() ||
            a2 < sizeof(struct might_net_rpc) ||
            !user_range_valid(a1, sizeof(struct might_net_rpc))) return (uint64_t)-1;
        const struct might_net_rpc* response = (const struct might_net_rpc*)(uintptr_t)a1;
        if (response->operation == MIGHT_NET_RPC_CLEANUP_OWNER) {
            uint32_t owner = response->owner_task_id;
            if (owner == 0 || owner >= MAX_TASKS || !net_cleanup_inflight[owner]) {
                return (uint64_t)-1;
            }
            net_cleanup_pending[owner] = 0;
            net_cleanup_inflight[owner] = 0;
            task_unblock_user((int)owner);
            return 0;
        }
        uint32_t owner = response->owner_task_id;
        if (owner == 0 || owner >= MAX_TASKS ||
            response->response_length > MIGHT_NET_RPC_DATA_CAPACITY) return (uint64_t)-1;
        struct net_rpc_slot* slot = &net_rpc_slots[owner];
        if (slot->state != NET_RPC_RUNNING ||
            slot->request.request_id != response->request_id) return (uint64_t)-1;
        slot->request.result = response->result;
        slot->request.address = response->address;
        slot->request.port = response->port;
        slot->request.response_length = response->response_length;
        for (uint32_t i = 0; i < response->response_length; i++) {
            slot->request.data[i] = response->data[i];
        }
        slot->state = NET_RPC_COMPLETE;
        task_unblock_user((int)owner);
        return 0;
    }
    else if (sys_num == SYS_YIELD) {
        schedule();
        return 0;
    }
    else if (sys_num == SYS_SLEEP) {
        uint32_t ms = (uint32_t)a1;
        uint32_t target_ticks = pit_get_ticks() + (ms * 30 / 1000) + 1;
        while (pit_get_ticks() < target_ticks) {
            __asm__ volatile ("sti; hlt; cli" : : : "memory");
            schedule();
        }
        return 0;
    }
    else if (sys_num == SYS_GET_TICKS) {
        return (uint64_t)pit_get_ticks();
    }
    else if (sys_num == SYS_TIME) {
        return (uint64_t)(pit_get_ticks() / 30);
    }
    else if (sys_num == SYS_GET_MEM) {
        return (uint64_t)get_ram_size_mb();
    } else if (sys_num == SYS_GET_MEM_INFO) {
        if (a2 < sizeof(struct kernel_mem_info) || !user_range_valid(a1, sizeof(struct kernel_mem_info))) {
            return (uint64_t)-1;
        }
        struct kernel_mem_info* info = (struct kernel_mem_info*)(uintptr_t)a1;
        uint32_t total = (uint32_t)get_ram_size_mb();
        uint64_t kernel_end_mb = ((uint64_t)(uintptr_t)&__kernel_end + 1024 * 1024 - 1) /
                                 (1024 * 1024);
        uint32_t used = kernel_end_mb > UINT32_MAX ? total : (uint32_t)kernel_end_mb;
        if (used > total) used = total;
        info->total_mb = total;
        info->used_mb = used;
        info->free_mb = total - used;
        return 0;
    } else if (sys_num == SYS_SET_WALLPAPER) {
        char input[MIGHT_FS_MAX_PATH];
        char path[sizeof(wallpaper_path)] = {0};
        if (!copy_user_string(a1, input, sizeof(input)) || !input[0]) return (uint64_t)-1;
        uint32_t length = 0;
        while (input[length]) {
            char value = input[length];
            input[length] = value >= 'a' && value <= 'z' ? value - ('a' - 'A') : value;
            length++;
        }
        if (input[0] == '/') {
            if (length >= sizeof(path)) return (uint64_t)-1;
            for (uint32_t i = 0; i <= length; i++) path[i] = input[i];
        } else {
            static const char prefix[] = "/SYS/WALLPAPERS/";
            uint32_t prefix_length = sizeof(prefix) - 1;
            uint32_t name_length = length;
            for (uint32_t i = 0; i < length; i++) {
                if (input[i] == '/') return (uint64_t)-1;
            }
            int has_extension = 0;
            for (uint32_t i = 0; i < length; i++) {
                if (input[i] == '.') has_extension = 1;
            }
            if (!has_extension) {
                if (name_length + 4 >= sizeof(path) - prefix_length) return (uint64_t)-1;
                input[name_length++] = '.';
                input[name_length++] = 'B';
                input[name_length++] = 'M';
                input[name_length++] = 'P';
                input[name_length] = '\0';
            }
            if (prefix_length + name_length >= sizeof(path)) return (uint64_t)-1;
            for (uint32_t i = 0; i < prefix_length; i++) path[i] = prefix[i];
            for (uint32_t i = 0; i <= name_length; i++) path[prefix_length + i] = input[i];
        }
        for (uint32_t i = 0; i < sizeof(wallpaper_path); i++) wallpaper_path[i] = path[i];
        return 0;
    } else if (sys_num == SYS_GET_WALLPAPER) {
        if (a2 == 0 || !user_range_valid(a1, a2)) return (uint64_t)-1;
        char* path = (char*)(uintptr_t)a1;
        uint32_t i = 0;
        for (; i + 1 < a2 && i < sizeof(wallpaper_path) && wallpaper_path[i]; i++) {
            path[i] = wallpaper_path[i];
        }
        path[i] = '\0';
        return i;
    } else if (sys_num == 98 || sys_num == 99) { /* SYS_CLIPBOARD_SET / SYS_CLIPBOARD_GET */
        static char kernel_clipboard[4096];
        static uint32_t kernel_clipboard_len = 0;
        if (sys_num == 98) {
            uint32_t len = (uint32_t)a2;
            if (len > 0 && !user_range_valid(a1, len)) return (uint64_t)-1;
            if (len >= sizeof(kernel_clipboard)) len = sizeof(kernel_clipboard) - 1;
            const char* src = (const char*)(uintptr_t)a1;
            for (uint32_t i = 0; i < len; i++) {
                kernel_clipboard[i] = src[i];
            }
            kernel_clipboard[len] = '\0';
            kernel_clipboard_len = len;
            return len;
        } else {
            uint32_t max_len = (uint32_t)a2;
            if (max_len == 0) return 0;
            if (!user_range_valid(a1, max_len)) return (uint64_t)-1;
            char* dst = (char*)(uintptr_t)a1;
            uint32_t to_copy = kernel_clipboard_len;
            if (to_copy >= max_len) to_copy = max_len - 1;
            for (uint32_t i = 0; i < to_copy; i++) {
                dst[i] = kernel_clipboard[i];
            }
            dst[to_copy] = '\0';
            return to_copy;
        }
    } else if (sys_num == 100) { /* SYS_DMESG */
        uint32_t max_len = (uint32_t)a2;
        if (max_len == 0) return 0;
        if (!user_range_valid(a1, max_len)) return (uint64_t)-1;
        return klog_read((char*)(uintptr_t)a1, max_len);
    } else if (sys_num == SYS_DESKTOP_REQUEST) {
        if (a1 < 1 || a1 > 5) return (uint64_t)-1;
        pending_desktop_request = (int)a1;
        return 0;
    } else if (sys_num == SYS_GET_DESKTOP_REQUEST) {
        int request = pending_desktop_request;
        pending_desktop_request = 0;
        return (uint64_t)request;
    } else if (sys_num == SYS_CLAIM_DISPLAY) {
        int current_task_id = task_get_current()->id;
        if (current_task_id == window_manager_task_id ||
            (display_owner_task_id && display_owner_task_id != current_task_id)) {
            return (uint64_t)-1;
        }
        if (!display_owner_task_id) {
            display_previous_input_owner_id = input_owner_task_id;
            display_owner_task_id = current_task_id;
            input_owner_task_id = current_task_id;
            keyboard_input_queue.head = 0;
            keyboard_input_queue.count = 0;
            mouse_input_queue.head = 0;
            mouse_input_queue.count = 0;
        }
        return 0;
    } else if (sys_num == SYS_RELEASE_DISPLAY) {
        int current_task_id = task_get_current()->id;
        if (!display_owner_task_id || display_owner_task_id != current_task_id) {
            return (uint64_t)-1;
        }
        display_owner_task_id = 0;
        input_owner_task_id = display_previous_input_owner_id > 0 ?
                              display_previous_input_owner_id : window_manager_task_id;
        display_previous_input_owner_id = 0;
        keyboard_input_queue.head = 0;
        keyboard_input_queue.count = 0;
        mouse_input_queue.head = 0;
        mouse_input_queue.count = 0;
        return 0;
    } else if (sys_num == SYS_GET_DISPLAY_OWNER) {
        return (uint64_t)display_owner_task_id;
    }
    else if (sys_num == SYS_EXIT) {
        kprint("\n[App Exited]\n");
        task_exit();
    } else if (sys_num == SYS_GET_SCREEN_SIZE) {
        return ((uint64_t)sys_fb.framebuffer_height << 32) | sys_fb.framebuffer_width;
    }
    else if (sys_num == SYS_BLIT_FRAMEBUFFER) {
        if (display_owner_task_id && display_owner_task_id != task_get_current()->id) {
            return (uint64_t)-1;
        }
        uint32_t width = (uint32_t)a2;
        uint32_t height = (uint32_t)a3;
        if (width == 0 || height == 0 || width > sys_fb.framebuffer_width ||
            height > sys_fb.framebuffer_height || width > FB_MAX_WIDTH ||
            height > FB_MAX_HEIGHT) {
            return (uint64_t)-1;
        }
        uint64_t bytes = (uint64_t)width * height * sizeof(uint32_t);
        uint64_t user_offset = a1 - USER_VADDR_BASE;
        if (a1 < USER_VADDR_BASE || user_offset > USER_VADDR_SIZE ||
            bytes > USER_VADDR_SIZE - user_offset) {
            return (uint64_t)-1;
        }

        const uint32_t* src = (const uint32_t*)(uintptr_t)a1;
        for (uint32_t y = 0; y < height; y++) {
            uint32_t* dst = &backbuffer[y * FB_MAX_WIDTH];
            for (uint32_t x = 0; x < width; x++) dst[x] = src[y * width + x];
        }
        flip_framebuffer();
        return bytes;
    }
    else if (sys_num == SYS_BLIT_FRAMEBUFFER_RECT) {
        if (display_owner_task_id && display_owner_task_id != task_get_current()->id) {
            return (uint64_t)-1;
        }
        uint32_t x = (uint32_t)a2;
        uint32_t y = (uint32_t)a3;
        uint32_t width = (uint32_t)a4;
        uint32_t height = (uint32_t)a5;
        uint32_t screen_width = sys_fb.framebuffer_width;
        uint32_t screen_height = sys_fb.framebuffer_height;
        if (!width || !height || x > screen_width || y > screen_height ||
            width > screen_width - x || height > screen_height - y ||
            screen_width > FB_MAX_WIDTH || screen_height > FB_MAX_HEIGHT) {
            return (uint64_t)-1;
        }
        uint64_t bytes = (uint64_t)width * height * sizeof(uint32_t);
        if (!user_range_valid(a1, bytes)) return (uint64_t)-1;
        flip_framebuffer_region((const uint32_t*)(uintptr_t)a1, x, y, width, height);
        return bytes;
    }

    /* === NETWORKING SYSCALL === */
    else if (sys_num == SYS_HTTP_GET) {
        return (uint64_t)-1;
    }

    return 0;
}

#define MAX_APPS 8
#define APP_BUFFER_SIZE USER_VADDR_SIZE
static uint8_t app_buffers[MAX_APPS][APP_BUFFER_SIZE] __attribute__((aligned(4096)));

static uint64_t place_user_string(uint8_t* pages, uint64_t* cursor, const char* text) {
    uint64_t length = 0;
    while (text[length]) length++;
    *cursor -= length + 1;
    for (uint64_t i = 0; i <= length; i++) pages[*cursor + i] = (uint8_t)text[i];
    return USER_VADDR_BASE + *cursor;
}

int execute_external_app(const char* filename, const char* arguments) {
    if (!filename || filename[0] == '\0') {
        kprint("Error: No filename specified.\n");
        return -1;
    }

    char app_path[MIGHT_FS_MAX_PATH];
    uint32_t path_length = 0;
    if (filename[0] != '/') {
        static const char prefix[] = "/SYS/";
        for (uint32_t i = 0; i < sizeof(prefix) - 1; i++) app_path[path_length++] = prefix[i];
    }
    for (uint32_t i = 0; filename[i]; i++) {
        if (path_length >= sizeof(app_path) - 1) {
            kprint("Error: System application path is too long.\n");
            return -1;
        }
        char value = filename[i];
        app_path[path_length++] = value >= 'a' && value <= 'z' ? value - ('a' - 'A') : value;
    }
    app_path[path_length] = '\0';

    const char* app_name = app_path;
    for (const char* p = app_path; *p; p++) {
        if (*p == '/') app_name = p + 1;
    }
    int launch_window_manager = string_compare((char*)app_name, "WM") == 0;
    int launch_init = string_compare((char*)app_name, "INIT") == 0;
    int launch_shell = string_compare((char*)app_name, "SH") == 0;
    int launch_network_service = string_compare((char*)app_name, "NETD") == 0;
    if (launch_init && init_task_id > 0) {
        kprint("[Init] /SYS/INIT is already running.\n");
        return 0;
    }
    if (launch_window_manager && window_manager_task_id) {
        kprint("[Init] /SYS/WM is already running.\n");
        return 0;
    }
    if (launch_network_service && network_service_task_id > 0) {
        kprint("[Init] /SYS/NETD is already running.\n");
        return 0;
    }
    if (launch_shell && window_manager_task_id &&
        input_owner_task_id != window_manager_task_id) {
        kprint("[Task Manager] Shell already active; reusing the existing /SYS/SH.\n");
        return input_owner_task_id;
    }

    int task_id = task_find_free_user_slot();
    if (task_id <= 0 || task_id > MAX_APPS) {
        kprint("Error: No isolated user task slot available.\n");
        return -1;
    }
    int buf_slot = task_id - 1;

    /* Обнуляем весь буфер перед загрузкой, чтобы очистить BSS и кучу бинарника */
    for (size_t i = 0; i < APP_BUFFER_SIZE; i++) {
        app_buffers[buf_slot][i] = 0;
    }

    read_file_bounded(app_path, (char*)app_buffers[buf_slot], APP_BUFFER_SIZE);

    if (app_buffers[buf_slot][0] == 0) {
        kprint("Error: File '");
        kprint(app_path);
        kprint("' not found or buffer empty.\n");
        return -1;
    }

    uint64_t elf_entry = elf64_load(app_buffers[buf_slot], APP_BUFFER_SIZE, app_buffers[buf_slot]);
    if (elf_entry != 0) {
        kprint("[ELF Loader] Successfully loaded ELF64 entry at ");
        kprint_int((int)elf_entry);
        kprint("\n");
    }
    else {
        kprint("Error: ");
        kprint(app_path);
        kprint(" is not a valid ELF64 executable; RUN supports ELF64 user programs only.\n");
        return -1;
    }

    kprint("[Task Manager] Spawning process for ");
    kprint(app_path);
    kprint("...\n");

    uint64_t string_cursor = USER_VADDR_SIZE - USER_STACK_SIZE - 512;
    uint64_t argv0 = place_user_string(app_buffers[buf_slot], &string_cursor, app_path);
    uint64_t argv1 = 0;
    int argc = 1;
    if (arguments && arguments[0]) {
        argv1 = place_user_string(app_buffers[buf_slot], &string_cursor, arguments);
        argc = 2;
    }
    uint64_t* user_argv = (uint64_t*)(app_buffers[buf_slot] + USER_VADDR_SIZE - USER_STACK_SIZE - 256);
    user_argv[0] = argv0;
    user_argv[1] = argv1;
    user_argv[2] = 0;
    uint64_t argv_address = USER_VADDR_BASE + USER_VADDR_SIZE - USER_STACK_SIZE - 256;
    uint64_t user_rsp = USER_VADDR_BASE + USER_VADDR_SIZE - 16;

    uint64_t cr3 = task_create_address_space(task_id, app_buffers[buf_slot]);
    if (!cr3) {
        kprint("Error: Could not create process page tables.\n");
        return -1;
    }
    elf64_apply_permissions(app_buffers[buf_slot], APP_BUFFER_SIZE, task_id);
    int created_task_id = task_create_user(elf_entry, cr3, app_buffers[buf_slot], app_path,
                                           user_rsp, argc, argv_address);
    if (created_task_id != task_id) {
        kprint("Error: Task limit reached (MAX_TASKS).\n");
        return -1;
    }

    kprint("[Task Manager] Started Process PID: ");
    kprint_int(created_task_id);
    kprint("\n");
    if (launch_window_manager) {
        keyboard_input_queue.head = 0;
        keyboard_input_queue.count = 0;
        mouse_input_queue.head = 0;
        mouse_input_queue.count = 0;
        window_manager_task_id = created_task_id;
        input_owner_task_id = created_task_id;
    } else if (launch_init) {
        init_task_id = created_task_id;
    } else if (launch_shell) {
        keyboard_input_queue.head = 0;
        keyboard_input_queue.count = 0;
        input_owner_task_id = created_task_id;
    } else if (launch_network_service) {
        network_service_task_id = created_task_id;
    }
    return 0;
}

void kmain(uint64_t multiboot_addr) {
    enable_sse();   // Первым делом включаем SSE (OSFXSR) в CR4
    serial_init();  // Инициализируем COM1 порт для логов QEMU (-serial stdio)
    idt_init();

    if (multiboot_addr != 0) {
        struct multiboot_tag *tag;
        for (tag = (struct multiboot_tag *)(multiboot_addr + 8);
             tag->type != 0;
             tag = (struct multiboot_tag *)((uint8_t *)tag + ((tag->size + 7) & ~7)))
        {
            if (tag->type == 8) {
                struct multiboot_tag_framebuffer *fb = (struct multiboot_tag_framebuffer *)tag;
                sys_fb = *fb;
                break;
            }
        }
    }

    if (sys_fb.framebuffer_width == 0) sys_fb.framebuffer_width = 1024;
    if (sys_fb.framebuffer_height == 0) sys_fb.framebuffer_height = 768;
    if (sys_fb.framebuffer_pitch == 0) sys_fb.framebuffer_pitch = sys_fb.framebuffer_width * 4;

    kprint("MIGHT OS kernel initialized. FB Mode: ");
    kprint_int(sys_fb.framebuffer_width);
    kprint("x");
    kprint_int(sys_fb.framebuffer_height);
    kprint(" Pitch: ");
    kprint_int(sys_fb.framebuffer_pitch);
    kprint("\n");

    pit_init(30);
    e1000_init();
    task_init();
    if (ps2_mouse_init()) kprint("[PS/2] Mouse input enabled.\n");
    else kprint("[PS/2] Mouse initialization failed; keyboard input remains available.\n");
    if (execute_external_app("/SYS/INIT", 0) < 0) {
        kprint("Fatal: Unable to start /SYS/INIT.\n");
    }
    __asm__ volatile ("sti");

    while (1) {
        schedule();
        __asm__ volatile ("hlt");
    }
}
