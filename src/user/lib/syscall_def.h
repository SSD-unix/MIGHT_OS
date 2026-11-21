#ifndef MIGHT_SYSCALL_H
#define MIGHT_SYSCALL_H

#include <stdint.h>

/* Core System Calls */
#define SYS_WRITE          1
#define SYS_READ_CHAR      2
#define SYS_CLEAR          3
#define SYS_TIME           4
#define SYS_READ_FILE      5
#define SYS_WRITE_FILE     6
#define SYS_LIST_FILES     7
#define SYS_DELETE_FILE    8
#define SYS_SPAWN          9
#define SYS_EXIT           60
#define SYS_YIELD          61
#define SYS_SLEEP          62
#define SYS_GET_TICKS      63
#define SYS_GET_MEM        64

/* Framebuffer syscalls used by the user-space compositor */
#define SYS_GET_SCREEN_SIZE 17
#define SYS_BLIT_FRAMEBUFFER 21
#define SYS_READ_STDOUT     22
#define SYS_POLL_INPUT      23

/* Network System Calls */
#define SYS_HTTP_GET       20

/* File Info Structure for SYS_LIST_FILES */
struct might_file_entry {
    char name[16];
    uint32_t size;
    uint32_t first_lba;
    uint8_t type; // 1=FILE, 2=DIR
    uint8_t used;
    uint8_t reserved[6];
};

#define MIGHT_INPUT_KEYBOARD 1
#define MIGHT_INPUT_MOUSE    2

#define MIGHT_KEY_BACKSPACE  0x100
#define MIGHT_KEY_ENTER      0x101
#define MIGHT_KEY_TAB        0x102
#define MIGHT_KEY_ESCAPE     0x103
#define MIGHT_KEY_LEFT       0x104
#define MIGHT_KEY_RIGHT      0x105
#define MIGHT_KEY_UP         0x106
#define MIGHT_KEY_DOWN       0x107
#define MIGHT_KEY_PAGE_UP    0x108
#define MIGHT_KEY_PAGE_DOWN  0x109

#define MIGHT_MOD_SHIFT      0x01
#define MIGHT_MOD_ALT        0x02
#define MIGHT_MOD_CTRL       0x04

struct might_input_event {
    uint32_t type;
    int32_t code;
    int32_t dx;
    int32_t dy;
    uint32_t buttons;
    uint32_t modifiers;
};

#endif
