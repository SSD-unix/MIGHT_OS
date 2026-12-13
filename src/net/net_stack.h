#ifndef MIGHT_NET_STACK_H
#define MIGHT_NET_STACK_H

#include <stdint.h>

int net_stack_init(void);
void net_stack_poll(void);
uint32_t net_stack_ticks(void);
int net_stack_is_configured(void);

#endif
