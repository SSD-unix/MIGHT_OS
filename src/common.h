#ifndef COMMON_H
#define COMMON_H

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

// Функция memcpy
void memcpy(u8 *src, u8 *dest, u32 bytes);
uint64_t might_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);

#endif
