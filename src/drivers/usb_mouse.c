#include "usb_mouse.h"
#include "lowlevel_io.h"

extern void serial_print(const char* str);

static inline uint32_t port_long_in(uint16_t port) {
    uint32_t result;
    __asm__ volatile("inl %1, %0" : "=a"(result) : "Nd"(port));
    return result;
}

static inline void port_long_out(uint16_t port, uint32_t data) {
    __asm__ volatile("outl %0, %1" : : "a"(data), "Nd"(port));
}

/* UHCI registers (relative to I/O BAR4) */
#define UHCI_USBCMD     0x00
#define UHCI_USBSTS     0x02
#define UHCI_USBINTR    0x04
#define UHCI_FRNUM      0x06
#define UHCI_FRBASEADD  0x08
#define UHCI_SOFMOD     0x0C
#define UHCI_PORTSC1    0x10
#define UHCI_PORTSC2    0x12

#define UHCI_TD_PTR_T   0x00000001u
#define UHCI_TD_PTR_Q   0x00000002u

#define UHCI_TD_ACTIVE  (1u << 23)
#define UHCI_TD_SPD     (1u << 29)
#define UHCI_TD_LS      (1u << 26)

#define UHCI_PID_SETUP  0x2Du
#define UHCI_PID_IN     0x69u
#define UHCI_PID_OUT    0xE1u

typedef struct {
    uint32_t link;
    uint32_t ctrl_sts;
    uint32_t token;
    uint32_t buffer;
} __attribute__((packed, aligned(16))) uhci_td_t;

typedef struct {
    uint32_t head;
    uint32_t elem;
} __attribute__((packed, aligned(16))) uhci_qh_t;

static uint32_t uhci_frames[1024] __attribute__((aligned(4096)));
static uhci_qh_t uhci_qh __attribute__((aligned(16)));
static uhci_td_t uhci_tds[4] __attribute__((aligned(16)));
static uint8_t usb_setup_pkt[8] __attribute__((aligned(16)));
static uint8_t usb_in_buf[8] __attribute__((aligned(16)));

static uint16_t uhci_io = 0;
static int usb_mouse_ready = 0;
static int usb_low_speed = 0;
static uint8_t usb_toggle = 0;

static uint32_t pci_cfg_read(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)slot << 11) | ((uint32_t)func << 8) | (off & 0xFCu);
    port_long_out(0xCF8, addr);
    return port_long_in(0xCFC);
}

static void pci_cfg_write(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off, uint32_t val) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)slot << 11) | ((uint32_t)func << 8) | (off & 0xFCu);
    port_long_out(0xCF8, addr);
    port_long_out(0xCFC, val);
}

static void io_wait_ms(int ms) {
    for (int i = 0; i < ms * 1000; i++) {
        __asm__ volatile("pause");
    }
}

static uint32_t td_token(uint8_t pid, uint8_t addr, uint8_t ep, uint8_t toggle, uint16_t maxlen) {
    uint32_t len_field = (maxlen == 0) ? 0x7FFu : (uint32_t)(maxlen - 1u);
    return ((uint32_t)pid) | ((uint32_t)addr << 8) | ((uint32_t)ep << 15) |
           ((uint32_t)toggle << 19) | (len_field << 21);
}

static int uhci_control(uint8_t dev_addr, uint8_t bmRequestType, uint8_t bRequest,
                        uint16_t wValue, uint16_t wIndex, uint16_t wLength) {
    usb_setup_pkt[0] = bmRequestType;
    usb_setup_pkt[1] = bRequest;
    usb_setup_pkt[2] = (uint8_t)(wValue & 0xFF);
    usb_setup_pkt[3] = (uint8_t)(wValue >> 8);
    usb_setup_pkt[4] = (uint8_t)(wIndex & 0xFF);
    usb_setup_pkt[5] = (uint8_t)(wIndex >> 8);
    usb_setup_pkt[6] = (uint8_t)(wLength & 0xFF);
    usb_setup_pkt[7] = (uint8_t)(wLength >> 8);

    uint32_t ls = usb_low_speed ? UHCI_TD_LS : 0;

    uhci_tds[0].link = (uint32_t)(uintptr_t)&uhci_tds[1];
    uhci_tds[0].ctrl_sts = UHCI_TD_ACTIVE | ls | (3u << 27);
    uhci_tds[0].token = td_token(UHCI_PID_SETUP, dev_addr, 0, 0, 8);
    uhci_tds[0].buffer = (uint32_t)(uintptr_t)usb_setup_pkt;

    /* Status stage (IN) */
    uhci_tds[1].link = UHCI_TD_PTR_T;
    uhci_tds[1].ctrl_sts = UHCI_TD_ACTIVE | ls | (3u << 27);
    uhci_tds[1].token = td_token(UHCI_PID_IN, dev_addr, 0, 1, 0);
    uhci_tds[1].buffer = 0;

    uhci_qh.elem = (uint32_t)(uintptr_t)&uhci_tds[0];
    for (int i = 0; i < 50000; i++) {
        if (!(uhci_tds[1].ctrl_sts & UHCI_TD_ACTIVE)) return 0;
        __asm__ volatile("pause");
    }
    uhci_qh.elem = UHCI_TD_PTR_T;
    return -1;
}

static void uhci_arm_int_in(void) {
    uint32_t ls = usb_low_speed ? UHCI_TD_LS : 0;
    uhci_tds[0].link = UHCI_TD_PTR_T;
    uhci_tds[0].ctrl_sts = UHCI_TD_ACTIVE | UHCI_TD_SPD | ls | (3u << 27);
    uhci_tds[0].token = td_token(UHCI_PID_IN, 1, 1, usb_toggle, 4);
    uhci_tds[0].buffer = (uint32_t)(uintptr_t)usb_in_buf;
    uhci_qh.elem = (uint32_t)(uintptr_t)&uhci_tds[0];
}

void usb_mouse_init(void) {
    usb_mouse_ready = 0;
    uhci_io = 0;

    for (uint16_t bus = 0; bus < 256 && !uhci_io; bus++) {
        for (uint8_t slot = 0; slot < 32 && !uhci_io; slot++) {
            for (uint8_t func = 0; func < 8; func++) {
                uint32_t vd = pci_cfg_read((uint8_t)bus, slot, func, 0);
                if ((vd & 0xFFFFu) == 0xFFFFu) {
                    if (func == 0) break;
                    continue;
                }
                uint32_t class_reg = pci_cfg_read((uint8_t)bus, slot, func, 0x08);
                uint8_t base_c = (uint8_t)(class_reg >> 24);
                uint8_t sub_c = (uint8_t)(class_reg >> 16);
                uint8_t prog_if = (uint8_t)(class_reg >> 8);
                if (base_c == 0x0C && sub_c == 0x03 && prog_if == 0x00) {
                    uint32_t bar4 = pci_cfg_read((uint8_t)bus, slot, func, 0x20);
                    if (bar4 & 1u) {
                        uhci_io = (uint16_t)(bar4 & 0xFFE0u);
                        uint32_t cmd = pci_cfg_read((uint8_t)bus, slot, func, 0x04);
                        pci_cfg_write((uint8_t)bus, slot, func, 0x04, cmd | 0x05u);
                        break;
                    }
                }
            }
        }
    }

    if (!uhci_io) return;

    port_word_out(uhci_io + UHCI_USBCMD, 0x0004); /* Host Controller Reset */
    io_wait_ms(10);
    port_word_out(uhci_io + UHCI_USBINTR, 0x0000);

    uhci_qh.head = UHCI_TD_PTR_T;
    uhci_qh.elem = UHCI_TD_PTR_T;
    for (int i = 0; i < 1024; i++) {
        uhci_frames[i] = (uint32_t)(uintptr_t)&uhci_qh | UHCI_TD_PTR_Q;
    }

    port_long_out(uhci_io + UHCI_FRBASEADD, (uint32_t)(uintptr_t)uhci_frames);
    port_word_out(uhci_io + UHCI_FRNUM, 0);
    port_byte_out(uhci_io + UHCI_SOFMOD, 64);
    port_word_out(uhci_io + UHCI_USBCMD, 0x0001); /* Run */

    /* Check Port 1 & Port 2 for connected USB device */
    uint16_t ports[2] = { UHCI_PORTSC1, UHCI_PORTSC2 };
    for (int p = 0; p < 2; p++) {
        uint16_t st = port_word_in(uhci_io + ports[p]);
        if (!(st & 0x0001u)) continue; /* Not connected */

        usb_low_speed = (st & 0x0100u) ? 1 : 0;
        port_word_out(uhci_io + ports[p], st | 0x0200u); /* Port Reset */
        io_wait_ms(50);
        port_word_out(uhci_io + ports[p], port_word_in(uhci_io + ports[p]) & ~0x0200u);
        io_wait_ms(10);
        port_word_out(uhci_io + ports[p], port_word_in(uhci_io + ports[p]) | 0x0004u); /* Enable */
        io_wait_ms(10);

        if (uhci_control(0, 0x00, 5, 1, 0, 0) == 0 &&     /* SET_ADDRESS(1) */
            uhci_control(1, 0x00, 9, 1, 0, 0) == 0) {     /* SET_CONFIGURATION(1) */
            uhci_control(1, 0x21, 11, 0, 0, 0);           /* SET_PROTOCOL(Boot=0) */
            usb_toggle = 0;
            uhci_arm_int_in();
            usb_mouse_ready = 1;
            serial_print("[USB] Tiny UHCI HID Mouse initialized.\n");
            return;
        }
    }
}

int usb_mouse_available(void) {
    return usb_mouse_ready;
}

int usb_mouse_poll(int32_t* dx, int32_t* dy, uint8_t* buttons) {
    if (!usb_mouse_ready) return 0;
    if (uhci_tds[0].ctrl_sts & UHCI_TD_ACTIVE) return 0;

    uint32_t sts = uhci_tds[0].ctrl_sts;
    if (sts & (1u << 22)) { /* Stalled */
        uhci_arm_int_in();
        return 0;
    }

    *buttons = usb_in_buf[0] & 0x07u;
    *dx = (int8_t)usb_in_buf[1];
    *dy = (int8_t)usb_in_buf[2];
    usb_toggle ^= 1;
    uhci_arm_int_in();
    return 1;
}
