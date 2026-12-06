#include "../lib/libmight.h"

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    if (might_request_desktop(MIGHT_DESKTOP_FILES) < 0) {
        might_print("Unable to open the File Manager.\n");
        return 1;
    }
    return 0;
}
