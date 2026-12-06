#include "../lib/libmight.h"

#define MV_PATH_SIZE 64

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: mv <source> <destination>\n");
        return 1;
    }

    char* source = argv[1];
    char* destination = source;
    while (*destination && *destination != ' ' && *destination != '\t') destination++;
    if (!*destination) {
        might_print("Usage: mv <source> <destination>\n");
        return 1;
    }
    *destination++ = '\0';
    while (*destination == ' ' || *destination == '\t') destination++;
    if (!*destination) {
        might_print("Usage: mv <source> <destination>\n");
        return 1;
    }

    struct might_file_entry destination_info;
    char target[MV_PATH_SIZE];
    if (might_get_file_info(destination, &destination_info) == 0 && destination_info.type == 2) {
        const char* basename = source;
        for (const char* current = source; *current; current++)
            if (*current == '/') basename = current + 1;
        uint32_t length = 0;
        while (destination[length] && length < sizeof(target) - 1) {
            target[length] = destination[length];
            length++;
        }
        if (length + 1 >= sizeof(target)) {
            might_print("mv: destination path is too long.\n");
            return 1;
        }
        if (length > 1) target[length++] = '/';
        for (uint32_t i = 0; basename[i]; i++) {
            if (length + 1 >= sizeof(target)) {
                might_print("mv: destination path is too long.\n");
                return 1;
            }
            target[length++] = basename[i];
        }
        target[length] = '\0';
        destination = target;
    }

    if (might_rename(source, destination) < 0) {
        might_print("mv: unable to move or rename path.\n");
        return 1;
    }
    return 0;
}
