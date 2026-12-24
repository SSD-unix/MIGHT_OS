#include <stdint.h>

extern void serial_print(const char *str);

/* Global stack canary used by GCC with -mstack-protector-guard=global.
 * Kept non-zero with a leading NUL byte to catch C-string overflows. */
uintptr_t __stack_chk_guard = 0x00595E9BD9A4C307ULL;

static void print_hex64(uintptr_t val) {
    static const char hex[] = "0123456789ABCDEF";
    char buf[19];
    buf[0] = '0';
    buf[1] = 'x';
    for (int i = 0; i < 16; i++) {
        buf[2 + i] = hex[(val >> ((15 - i) * 4)) & 0xF];
    }
    buf[18] = '\0';
    serial_print(buf);
}

__attribute__((noreturn))
void __stack_chk_fail(void) {
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    __asm__ volatile("cli");
    serial_print("\n[KERNEL PANIC] Stack smashing detected! caller=");
    print_hex64(caller);
    serial_print("\nSystem halted.\n");
    for (;;) {
        __asm__ volatile("hlt");
    }
}
