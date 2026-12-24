#ifndef MIGHT_KLOG_H
#define MIGHT_KLOG_H

#include <stdint.h>

void klog_append(const char* str);
uint32_t klog_read(char* dst, uint32_t max_len);

#endif
