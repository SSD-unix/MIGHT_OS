#include "../lib/libmight.h"

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: rm <path>\n");
        return 1;
    }
    if (might_delete_file(argv[1]) < 0) {
        might_print("rm: unable to remove path (directories must be empty).\n");
        return 1;
    }
    return 0;
}
