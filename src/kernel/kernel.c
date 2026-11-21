/* kernel/kernel.c - MIGHT OS Kernel Core (UEFI GOP & Multiboot2 Direct LFB) */
#include "../common.h"
#include "../drivers/lowlevel_io.h"
#include "../drivers/pit.h"
#include "../drivers/idt.h"
#include "../drivers/e1000.h"
#include "fs.h"
#include "utils.h"
#include "task.h"
#include "../drivers/wget.h"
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
static uint8_t mouse_packet[3];
static uint8_t mouse_packet_index;
static uint8_t keyboard_extended;
static uint8_t keyboard_shift;
static uint8_t keyboard_alt;
static uint8_t keyboard_ctrl;
static uint8_t keyboard_caps_lock;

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

    event->type = 2;
    event->code = 0;
    event->dx = (int8_t)mouse_packet[1];
    event->dy = -(int8_t)mouse_packet[2];
    event->buttons = mouse_packet[0] & 0x07;
    set_input_modifiers(event);
    return 1;
}

static int poll_input_event(struct kernel_input_event* event) {
    uint8_t status = port_byte_in(0x64);
    if (!(status & 0x01)) return 0;
    uint8_t data = port_byte_in(0x60);
    return (status & 0x20) ? translate_mouse_byte(data, event)
                           : translate_keyboard_byte(data, event);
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
    if (!ps2_wait_input_empty()) return 0;
    port_byte_out(0x64, 0x60);
    if (!ps2_wait_input_empty()) return 0;
    port_byte_out(0x60, command);
    return ps2_send_mouse_command(0xF6) && ps2_send_mouse_command(0xF4);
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

extern int execute_external_app(const char* filename, const char* arguments);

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
        if (port_byte_in(0x64) & 0x01) {
            uint8_t scancode = port_byte_in(0x60);
            if (!(scancode & 0x80) && scancode <= 0x39) {
                char c = scancode_to_char[(int)scancode];
                return (uint64_t)(unsigned char)c;
            }
        }
        return 0;
    }
    else if (sys_num == SYS_CLEAR) {
        force_reset_terminal();
        return 0;
    }
    else if (sys_num == SYS_READ_FILE) {
        char* fname = (char*)a1;
        char* buf = (char*)a2;
        read_file(fname, buf);
        return 0;
    }
    else if (sys_num == SYS_WRITE_FILE) {
        char* fname = (char*)a1;
        char* data = (char*)a2;
        write_file(fname, data);
        return 0;
    }
    else if (sys_num == SYS_LIST_FILES) {
        struct MightInode* out_entries = (struct MightInode*)a1;
        int max_entries = (int)a2;
        return (uint64_t)fs_get_entries(out_entries, max_entries);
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
        if (!user_range_valid(a1, sizeof(struct kernel_input_event))) return (uint64_t)-1;
        return (uint64_t)poll_input_event((struct kernel_input_event*)(uintptr_t)a1);
    }
    else if (sys_num == SYS_DELETE_FILE) {
        char* fname = (char*)a1;
        remove_file(fname);
        return 0;
    }
    else if (sys_num == SYS_SPAWN) {
        char bin_name[32];
        char arguments[64];
        if (!copy_user_string(a1, bin_name, sizeof(bin_name))) return (uint64_t)-1;
        if (a2 && !copy_user_string(a2, arguments, sizeof(arguments))) return (uint64_t)-1;
        return (uint64_t)execute_external_app(bin_name, a2 ? arguments : 0);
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
        }
        return 0;
    }
    else if (sys_num == SYS_GET_TICKS) {
        return (uint64_t)pit_get_ticks();
    }
    else if (sys_num == SYS_GET_MEM) {
        return (uint64_t)get_ram_size_mb();
    }
    else if (sys_num == SYS_EXIT) {
        kprint("\n[App Exited]\n");
        task_exit();
    } else if (sys_num == SYS_GET_SCREEN_SIZE) {
        return ((uint64_t)sys_fb.framebuffer_height << 32) | sys_fb.framebuffer_width;
    }
    else if (sys_num == SYS_BLIT_FRAMEBUFFER) {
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

    /* === NETWORKING SYSCALL === */
    else if (sys_num == SYS_HTTP_GET) {
        const char* ip = (const char*)a1;
        const char* path = (const char*)a2;

        if (!path || path[0] == '\0') path = "/";

        wget_download(ip, path);
        return 0;
    }

    return 0;
}

#define MAX_APPS 4
#define APP_BUFFER_SIZE (8 * 1024 * 1024) // 8 MB под бинарник, BSS и Heap браузера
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

    read_file((char*)filename, (char*)app_buffers[buf_slot]);

    if (app_buffers[buf_slot][0] == 0) {
        kprint("Error: File '");
        kprint(filename);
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
        kprint(filename);
        kprint(" is not a valid ELF64 executable; RUN supports ELF64 user programs only.\n");
        return -1;
    }

    kprint("[Task Manager] Spawning process for ");
    kprint(filename);
    kprint("...\n");

    uint64_t string_cursor = USER_VADDR_SIZE - USER_STACK_SIZE - 512;
    uint64_t argv0 = place_user_string(app_buffers[buf_slot], &string_cursor, filename);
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
    int created_task_id = task_create_user(elf_entry, cr3, app_buffers[buf_slot], filename,
                                           user_rsp, argc, argv_address);
    if (created_task_id != task_id) {
        kprint("Error: Task limit reached (MAX_TASKS).\n");
        return -1;
    }

    kprint("[Task Manager] Started Process PID: ");
    kprint_int(created_task_id);
    kprint("\n");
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
    execute_external_app("/SYS/WM", 0);
    __asm__ volatile ("sti");

    while (1) {
        schedule();
        __asm__ volatile ("hlt");
    }
}
