#ifndef MIGHT_BROWSER_H
#define MIGHT_BROWSER_H

#include <stdint.h>

void browser_initialize(const char* initial_url, uint32_t width, uint32_t height);
int browser_poll(void);
void browser_render(uint32_t* target, uint32_t target_stride, uint32_t target_height,
                    int32_t x, int32_t y, uint32_t width, uint32_t height);
void browser_handle_click(int32_t x, int32_t y);
int browser_handle_key(int32_t key, uint32_t modifiers);

#endif
