#include "../lib/libmight.h"

int main(void) {
    struct might_mem_info info;
    if (might_get_mem_info(&info) < 0) {
        might_print("free: failed to query memory info.\n");
        return 1;
    }

    might_print("              total        used        free\n");
    might_print("Mem:      ");
    might_print_int((int)info.total_mb);
    might_print(" MB      ");
    might_print_int((int)info.used_mb);
    might_print(" MB      ");
    might_print_int((int)info.free_mb);
    might_print(" MB\n");
    return 0;
}
