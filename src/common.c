/*------------------------------------------------------------------------------
*	Guide:	01-KERNEL
*	File:	ex01 / common.c
*	Title:	Всякие удобные константы, типы и функции
* ------------------------------------------------------------------------------
*	Description:
* ----------------------------------------------------------------------------*/


#include "common.h"

void	memcpy(u8 *src, u8 *dest, u32 bytes)
{
	u32 i;

	i = 0;
	while (i < bytes)
	{
		dest[i] = src[i];
		i++;
	}

	uint64_t might_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5)
	{
	    uint64_t ret;
	    register uint64_t r10 __asm__("r10") = a4;
	    register uint64_t r8 __asm__("r8") = a5;
	    __asm__ volatile (
	        "int $0x80"
	        : "=a"(ret)
	        : "a"(num), "D"(a1), "S"(a2), "d"(a3), "r"(r10), "r"(r8)
	        : "rcx", "r11", "memory"
	    );
	    return ret;
	}
}