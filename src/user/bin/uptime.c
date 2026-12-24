#include "../lib/libmight.h"

int main(void) {
    uint32_t ticks = might_get_ticks();
    uint32_t total_sec = ticks / 30;
    uint32_t hours = total_sec / 3600;
    uint32_t mins = (total_sec % 3600) / 60;
    uint32_t secs = total_sec % 60;

    might_print("up ");
    might_print_int((int)hours);
    might_print("h ");
    might_print_int((int)mins);
    might_print("m ");
    might_print_int((int)secs);
    might_print("s (");
    might_print_int((int)ticks);
    might_print(" ticks)\n");
    return 0;
}
