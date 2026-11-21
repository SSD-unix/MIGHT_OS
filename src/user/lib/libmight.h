#ifndef LIB_MIGHT_H
#define LIB_MIGHT_H

#include "syscall_def.h"
#include <stddef.h>

/* Low-level syscall invocation */
static inline uint64_t might_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    uint64_t ret;
    register uint64_t r10 __asm__("r10") = a4;
    register uint64_t r8  __asm__("r8")  = a5;
    __asm__ volatile (
        "int $0x80"
        : "=a"(ret)
        : "a"(num), "D"(a1), "S"(a2), "d"(a3), "r"(r10), "r"(r8)
        : "rcx", "r11", "memory"
    );
    return ret;
}

/* Userland Library Functions */
static inline void might_print(const char* str) {
    if (!str) return;
    int len = 0;
    while (str[len]) len++;
    might_syscall(SYS_WRITE, 0, (uint64_t)str, len, 0, 0);
}

static inline void might_print_char(char c) {
    char s[2] = {c, '\0'};
    might_syscall(SYS_WRITE, 0, (uint64_t)s, 1, 0, 0);
}

static inline char might_read_char(void) {
    char c = 0;
    while (!c) {
        c = (char)might_syscall(SYS_READ_CHAR, 0, 0, 0, 0, 0);
        if (!c) {
            might_syscall(SYS_YIELD, 0, 0, 0, 0, 0);
        }
    }
    return c;
}

static inline void might_read_line(char* buf, int max_len) {
    int idx = 0;
    while (idx < max_len - 1) {
        char c = might_read_char();
        if (c == '\n' || c == '\r') {
            might_print_char('\n');
            break;
        } else if (c == '\b') {
            if (idx > 0) {
                idx--;
                might_print_char('\b');
            }
        } else if (c >= 32 && c <= 126) {
            buf[idx++] = c;
            might_print_char(c);
        }
    }
    buf[idx] = '\0';
}

static inline void might_exit(int code) {
    might_syscall(SYS_EXIT, code, 0, 0, 0, 0);
    while (1) { }
}

static inline void might_clear(void) {
    might_syscall(SYS_CLEAR, 0, 0, 0, 0, 0);
}

static inline int might_read_file(const char* filename, char* buf) {
    return (int)might_syscall(SYS_READ_FILE, (uint64_t)filename, (uint64_t)buf, 0, 0, 0);
}

static inline int might_write_file(const char* filename, const char* data) {
    return (int)might_syscall(SYS_WRITE_FILE, (uint64_t)filename, (uint64_t)data, 0, 0, 0);
}

static inline int might_delete_file(const char* filename) {
    return (int)might_syscall(SYS_DELETE_FILE, (uint64_t)filename, 0, 0, 0, 0);
}

static inline int might_list_files(struct might_file_entry* entries, int max_entries) {
    return (int)might_syscall(SYS_LIST_FILES, (uint64_t)entries, max_entries, 0, 0, 0);
}

static inline int might_spawn(const char* bin_name) {
    return (int)might_syscall(SYS_SPAWN, (uint64_t)bin_name, 0, 0, 0, 0);
}

static inline int might_spawn_with_args(const char* bin_name, const char* arguments) {
    return (int)might_syscall(SYS_SPAWN, (uint64_t)bin_name, (uint64_t)arguments, 0, 0, 0);
}

static inline uint32_t might_get_ticks(void) {
    return (uint32_t)might_syscall(SYS_GET_TICKS, 0, 0, 0, 0, 0);
}

static inline void might_sleep(uint32_t ms) {
    might_syscall(SYS_SLEEP, ms, 0, 0, 0, 0);
}

static inline void might_yield(void) {
    might_syscall(SYS_YIELD, 0, 0, 0, 0, 0);
}

static inline int might_get_mem_mb(void) {
    return (int)might_syscall(SYS_GET_MEM, 0, 0, 0, 0, 0);
}

static inline uint64_t might_get_screen_size(void) {
    return might_syscall(SYS_GET_SCREEN_SIZE, 0, 0, 0, 0, 0);
}

static inline int might_blit_framebuffer(const uint32_t* pixels, uint32_t width, uint32_t height) {
    return (int)might_syscall(SYS_BLIT_FRAMEBUFFER, (uint64_t)pixels, width, height, 0, 0);
}

static inline int might_read_stdout(char* buffer, uint32_t capacity) {
    return (int)might_syscall(SYS_READ_STDOUT, (uint64_t)buffer, capacity, 0, 0, 0);
}

static inline int might_poll_input(struct might_input_event* event) {
    return (int)might_syscall(SYS_POLL_INPUT, (uint64_t)event, 0, 0, 0, 0);
}

/* Helpers */
static inline int might_strcmp(const char* s1, const char* s2) {
    while (*s1 && (*s1 == *s2)) { s1++; s2++; }
    return *(const unsigned char*)s1 - *(const unsigned char*)s2;
}

static inline void might_print_int(int64_t n) {
    if (n == 0) {
        might_print_char('0');
        return;
    }
    char buf[32];
    int i = 0;
    int neg = 0;
    if (n < 0) {
        neg = 1;
        n = -n;
    }
    while (n > 0) {
        buf[i++] = '0' + (n % 10);
        n /= 10;
    }
    if (neg) buf[i++] = '-';
    for (int j = 0; j < i / 2; j++) {
        char tmp = buf[j];
        buf[j] = buf[i - 1 - j];
        buf[i - 1 - j] = tmp;
    }
    buf[i] = '\0';
    might_print(buf);
}

#endif
