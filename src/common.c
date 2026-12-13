/*------------------------------------------------------------------------------
*	Guide:	01-KERNEL
*	File:	ex01 / common.c
*	Title:	Всякие удобные константы, типы и функции
* ------------------------------------------------------------------------------
*	Description:
* ----------------------------------------------------------------------------*/


#include "common.h"

void *memcpy(void *dest, const void *src, size_t bytes) {
    u8 *d = dest;
    const u8 *s = src;
    for (size_t i = 0; i < bytes; i++) d[i] = s[i];
    return dest;
}

void *memmove(void *dest, const void *src, size_t bytes) {
    u8 *d = dest;
    const u8 *s = src;
    if ((uintptr_t)d < (uintptr_t)s) {
        for (size_t i = 0; i < bytes; i++) d[i] = s[i];
    } else if ((uintptr_t)d > (uintptr_t)s) {
        while (bytes) {
            bytes--;
            d[bytes] = s[bytes];
        }
    }
    return dest;
}

void *memset(void *dest, int value, size_t bytes) {
    u8 *d = dest;
    for (size_t i = 0; i < bytes; i++) d[i] = (u8)value;
    return dest;
}

int memcmp(const void *left, const void *right, size_t bytes) {
    const u8 *a = left;
    const u8 *b = right;
    for (size_t i = 0; i < bytes; i++) {
        if (a[i] != b[i]) return (int)a[i] - (int)b[i];
    }
    return 0;
}

size_t strlen(const char *string) {
    size_t length = 0;
    while (string[length]) length++;
    return length;
}

char *strncpy(char *dest, const char *src, size_t count) {
    size_t i = 0;
    while (i < count && src[i]) {
        dest[i] = src[i];
        i++;
    }
    while (i < count) dest[i++] = '\0';
    return dest;
}

int strncmp(const char *left, const char *right, size_t count) {
    for (size_t i = 0; i < count; i++) {
        unsigned char a = (unsigned char)left[i];
        unsigned char b = (unsigned char)right[i];
        if (a != b || !a || !b) return (int)a - (int)b;
    }
    return 0;
}

int tolower(int character) {
    return character >= 'A' && character <= 'Z' ? character - 'A' + 'a' : character;
}

int atoi(const char *string) {
    int sign = 1;
    int value = 0;
    while (*string == ' ' || *string == '\t' || *string == '\n') string++;
    if (*string == '-' || *string == '+') {
        if (*string++ == '-') sign = -1;
    }
    while (*string >= '0' && *string <= '9') {
        value = value * 10 + (*string++ - '0');
    }
    return sign * value;
}