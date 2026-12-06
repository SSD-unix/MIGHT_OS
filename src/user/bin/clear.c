#include "../lib/libmight.h"

int main(int argc, char** argv) {
    (void)argv;
    if (argc != 1) {
        might_print("Usage: clear\n");
        return 1;
    }
    might_clear();
    return 0;
}
