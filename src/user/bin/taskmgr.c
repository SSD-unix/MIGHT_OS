#include "../lib/libmight.h"

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    if (might_request_desktop(MIGHT_DESKTOP_TASKS) < 0) {
        might_print("Unable to open Task Manager.\n");
        return 1;
    }
    return 0;
}
