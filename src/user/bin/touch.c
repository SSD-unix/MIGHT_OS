#include "../lib/libmight.h"

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: touch <file>\n");
        return 1;
    }

    struct might_file_entry info;
    if (might_get_file_info(argv[1], &info) == 0) {
        if (info.type == 1) return 0;
        might_print("touch: path is not a file.\n");
        return 1;
    }
    if (might_write_file_sized(argv[1], 0, 0,
                               MIGHT_WRITE_CREATE | MIGHT_WRITE_EXCLUSIVE) < 0) {
        might_print("touch: unable to create file.\n");
        return 1;
    }
    return 0;
}
