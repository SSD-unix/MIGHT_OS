#include "../lib/libmight.h"

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: RUN <binary_name>\n");
        return 1;
    }

    if (might_spawn(argv[1]) < 0) {
        might_print("RUN: unable to launch ");
        might_print(argv[1]);
        might_print("\n");
        return 1;
    }
    return 0;
}
