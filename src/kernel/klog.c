#include "klog.h"

#define KLOG_CAP 16384

static char klog_buf[KLOG_CAP];
static uint32_t klog_head = 0;
static uint32_t klog_len = 0;

void klog_append(const char* str) {
    if (!str) return;
    for (uint32_t i = 0; str[i]; i++) {
        uint32_t pos = (klog_head + klog_len) % KLOG_CAP;
        klog_buf[pos] = str[i];
        if (klog_len < KLOG_CAP) {
            klog_len++;
        } else {
            klog_head = (klog_head + 1) % KLOG_CAP;
        }
    }
}

uint32_t klog_read(char* dst, uint32_t max_len) {
    if (!dst || max_len == 0) return 0;
    uint32_t to_copy = klog_len;
    if (to_copy >= max_len) to_copy = max_len - 1;
    uint32_t start = klog_len > to_copy ? (klog_head + (klog_len - to_copy)) % KLOG_CAP : klog_head;
    for (uint32_t i = 0; i < to_copy; i++) {
        dst[i] = klog_buf[(start + i) % KLOG_CAP];
    }
    dst[to_copy] = '\0';
    return to_copy;
}
