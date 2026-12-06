#include "../lib/libmight.h"

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: mkdir <path>\n");
        return 1;
    }
    if (might_mkdir(argv[1]) < 0) {
        might_print("mkdir: unable to create directory.\n");
        return 1;
    }
    return 0;
}
