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
#define SYS_GET_MEM_INFO   65
#define SYS_SET_WALLPAPER  66
#define SYS_GET_WALLPAPER  67
#define SYS_DESKTOP_REQUEST 68
#define SYS_GET_DESKTOP_REQUEST 69
#define SYS_BLIT_FRAMEBUFFER_RECT 70
#define SYS_LIST_DIRECTORY 71
#define SYS_MKDIR          72
#define SYS_UNLINK         73
#define SYS_STAT           74
#define SYS_RENAME         75
#define SYS_GET_TERMINAL_CLEAR 76
#define SYS_GET_TASKS      77
#define SYS_KILL_TASK      78
#define SYS_SOCKET         79
#define SYS_CONNECT        80
#define SYS_BIND           81
#define SYS_LISTEN          82
#define SYS_ACCEPT          83
#define SYS_SEND            84
#define SYS_RECV            85
#define SYS_SENDTO          86
#define SYS_RECVFROM        87
#define SYS_CLOSE           88
#define SYS_DNS_LOOKUP      89
#define SYS_CLAIM_DISPLAY   90
#define SYS_RELEASE_DISPLAY 91
#define SYS_GET_DISPLAY_OWNER 92
#define SYS_NET_FRAME_SEND 93
#define SYS_NET_FRAME_RECEIVE 94
#define SYS_NET_GET_MAC 95
#define SYS_NET_RPC_GET 96
#define SYS_NET_RPC_COMPLETE 97
#define SYS_CLIPBOARD_SET   98
#define SYS_CLIPBOARD_GET   99
#define SYS_DMESG           100
#define MIGHT_PATH_MAX 64

#define MIGHT_WRITE_CREATE    0x01
#define MIGHT_WRITE_TRUNCATE  0x02
#define MIGHT_WRITE_EXCLUSIVE 0x04
#define MIGHT_WRITE_APPEND    0x08

#define MIGHT_TASK_READY   1
#define MIGHT_TASK_RUNNING 2

struct might_process_info {
    uint32_t pid;
    int32_t parent_pid;
    uint32_t state;
    char name[32];
};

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

struct might_mem_info {
    uint32_t total_mb;
    uint32_t used_mb;
    uint32_t free_mb;
};

#define MIGHT_DESKTOP_ABOUT 1
#define MIGHT_DESKTOP_FILES 2
#define MIGHT_DESKTOP_SETTINGS 3
#define MIGHT_DESKTOP_TASKS 4
#define MIGHT_DESKTOP_BROWSER 5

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
