#include "idt.h"
#include "lowlevel_io.h"
#include "pit.h"

struct idt_entry {
    uint16_t base_low;
    uint16_t sel;
    uint8_t always0;
    uint8_t flags;
    uint16_t base_mid;
    uint32_t base_high;
    uint32_t reserved;
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct idt_entry idt[256];
static struct idt_ptr idtp;

extern void irq0_handler(void);
extern void irq12_handler(void);
extern void isr80_handler(void);
extern void exception14_handler(void);
extern void exception13_handler(void);
extern void exception6_handler(void);

void idt_init(void) {
    idtp.limit = sizeof(idt) - 1;
    idtp.base = (uint64_t)&idt;

    for (int i = 0; i < 256; i++) {
        idt_set_gate(i, 0, 0, 0);
    }

    // IRQ0 PIT Timer (Kernel ring 0)
    idt_set_gate(32, (uint64_t)irq0_handler, 0x08, 0x8E);
    idt_set_gate(44, (uint64_t)irq12_handler, 0x08, 0x8E);
    idt_set_gate(6, (uint64_t)exception6_handler, 0x08, 0x8E);
    idt_set_gate(13, (uint64_t)exception13_handler, 0x08, 0x8E);
    idt_set_gate(14, (uint64_t)exception14_handler, 0x08, 0x8E);

    // INT 0x80 System Call Gate (DPL=3 so userspace can call it!)
    // 0xEE = Present (0x80) | DPL 3 (0x60) | 64-bit Interrupt Gate (0x0E)
    idt_set_gate(0x80, (uint64_t)isr80_handler, 0x08, 0xEE);

    __asm__ volatile ("lidt %0" : : "m"(idtp));

    // PIC init
    port_byte_out(0x20, 0x11);
    port_byte_out(0xA0, 0x11);
    port_byte_out(0x21, 0x20);
    port_byte_out(0xA1, 0x28);
    port_byte_out(0x21, 0x04);
    port_byte_out(0xA1, 0x02);
    port_byte_out(0x21, 0x01);
    port_byte_out(0xA1, 0x01);
    port_byte_out(0x21, 0xFE);
    port_byte_out(0xA1, 0xFF);

    __asm__ volatile ("sti");
}

void idt_set_gate(uint8_t num, uint64_t base, uint16_t sel, uint8_t flags) {
    idt[num].base_low  = (uint16_t)(base & 0xFFFF);
    idt[num].base_mid  = (uint16_t)((base >> 16) & 0xFFFF);
    idt[num].base_high = (uint32_t)((base >> 32) & 0xFFFFFFFF);
    idt[num].sel       = sel;
    idt[num].always0   = 0;
    idt[num].flags     = flags;
    idt[num].reserved  = 0;
}
