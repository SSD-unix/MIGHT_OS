#include "../lib/libmight.h"

int main(void) {
    static char buf[8192];
    int n = might_dmesg(buf, sizeof(buf));
    if (n < 0) {
        might_print("dmesg: failed to read kernel log.\n");
        return 1;
    }
    if (n > 0) {
        might_write_stdout(buf, (uint32_t)n);
    }
    return 0;
}
