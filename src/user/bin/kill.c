#include "../lib/libmight.h"

static int parse_pid(const char* s, uint32_t* out) {
    if (!s || !s[0]) return -1;
    uint32_t val = 0;
    for (int i = 0; s[i]; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        uint32_t next = val * 10u + (uint32_t)(s[i] - '0');
        if (next < val) return -1;
        val = next;
    }
    if (val == 0) return -1;
    *out = val;
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1]) {
        might_print("Usage: kill <pid>\n");
        return 1;
    }

    uint32_t pid = 0;
    if (parse_pid(argv[1], &pid) < 0) {
        might_print("kill: invalid pid.\n");
        return 1;
    }

    if (might_kill_task(pid) < 0) {
        might_print("kill: failed to terminate process.\n");
        return 1;
    }
    return 0;
}
