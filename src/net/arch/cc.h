#ifndef MIGHT_LWIP_CC_H
#define MIGHT_LWIP_CC_H

#include <stdint.h>
#include <stddef.h>

#define BYTE_ORDER LITTLE_ENDIAN
#define LWIP_NO_CTYPE_H 1
#define LWIP_PLATFORM_DIAG(message) do { } while (0)
#define LWIP_PLATFORM_ASSERT(message) lwip_port_assert((message), __FILE__, __LINE__)
#define LWIP_RAND() lwip_port_random()

void lwip_port_assert(const char *message, const char *file, int line);
uint32_t lwip_port_random(void);

#endif
