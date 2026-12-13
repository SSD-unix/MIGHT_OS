#ifndef COMMON_H
#define COMMON_H

#include <stddef.h>
#include <stdint.h>   // уже определяет int8_t, int16_t, int32_t и т.д.

// Сокращения (u8, u16 и т.д.) оставляем, они базируются на стандартных типах
typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t   s8;
typedef int16_t  s16;
typedef int32_t  s32;

#define SYS_WRITE          1
#define SYS_READ_CHAR      2
#define SYS_CLEAR          3
#define SYS_TIME           4
#define SYS_READ_FILE      5
#define SYS_WRITE_FILE     6
#define SYS_LIST_FILES     7
#define SYS_DELETE_FILE    8
#define SYS_SPAWN          9
#define SYS_GET_SCREEN_SIZE 17
#define SYS_HTTP_GET       20
#define SYS_BLIT_FRAMEBUFFER 21
#define SYS_READ_STDOUT    22
#define SYS_POLL_INPUT     23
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

void *memcpy(void *dest, const void *src, size_t bytes);
void *memmove(void *dest, const void *src, size_t bytes);
void *memset(void *dest, int value, size_t bytes);
int memcmp(const void *left, const void *right, size_t bytes);
size_t strlen(const char *string);
char *strncpy(char *dest, const char *src, size_t count);
int strncmp(const char *left, const char *right, size_t count);
int tolower(int character);
int atoi(const char *string);

#endif
