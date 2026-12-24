#include "../lib/libmight.h"

int main(int argc, char** argv) {
    int all = (argc > 1 && argv[1] && argv[1][0] == '-' && argv[1][1] == 'a' && argv[1][2] == '\0');
    if (all) {
        might_print("MIGHT_OS might 1.1 x86_64\n");
    } else {
        might_print("MIGHT_OS\n");
    }
    return 0;
}
