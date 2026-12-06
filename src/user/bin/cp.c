#include "../lib/libmight.h"

#define CP_CHUNK_SIZE 4096

static int same_path(const char* left, const char* right) {
    while (*left && *right) {
        char a = *left++;
        char b = *right++;
        if (a >= 'a' && a <= 'z') a -= 'a' - 'A';
        if (b >= 'a' && b <= 'z') b -= 'a' - 'A';
        if (a != b) return 0;
    }
    return *left == '\0' && *right == '\0';
}

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: cp <source> <destination>\n");
        return 1;
    }

    char* source = argv[1];
    char* destination = source;
    while (*destination && *destination != ' ' && *destination != '\t') destination++;
    if (!*destination) {
        might_print("Usage: cp <source> <destination>\n");
        return 1;
    }
    *destination++ = '\0';
    while (*destination == ' ' || *destination == '\t') destination++;
    if (!*destination) {
        might_print("cp: invalid or identical paths.\n");
        return 1;
    }

    struct might_file_entry info;
    if (might_get_file_info(source, &info) < 0 || info.type != 1) {
        might_print("cp: source is not a file.\n");
        return 1;
    }

    char target[64];
    struct might_file_entry destination_info;
    if (might_get_file_info(destination, &destination_info) == 0 &&
        destination_info.type == 2) {
        const char* basename = source;
        for (const char* current = source; *current; current++)
            if (*current == '/') basename = current + 1;
        uint32_t length = 0;
        while (destination[length] && length < sizeof(target) - 1) {
            target[length] = destination[length];
            length++;
        }
        if (length + 1 >= sizeof(target)) {
            might_print("cp: destination path is too long.\n");
            return 1;
        }
        if (length > 1) target[length++] = '/';
        for (uint32_t i = 0; basename[i]; i++) {
            if (length + 1 >= sizeof(target)) {
                might_print("cp: destination path is too long.\n");
                return 1;
            }
            target[length++] = basename[i];
        }
        target[length] = '\0';
        destination = target;
    }
    if (same_path(source, destination)) {
        might_print("cp: source and destination are identical.\n");
        return 1;
    }

    char buffer[CP_CHUNK_SIZE];
    if (might_write_file_sized(destination, 0, 0,
                               MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE) < 0) {
        might_print("cp: unable to create destination.\n");
        return 1;
    }

    uint32_t offset = 0;
    while (offset < info.size) {
        uint32_t amount = info.size - offset;
        if (amount > sizeof(buffer)) amount = sizeof(buffer);
        int read = might_read_file_range(source, buffer, amount, offset);
        if (read <= 0 || might_write_file_sized(destination, buffer, (uint32_t)read,
                                                MIGHT_WRITE_APPEND) < 0) {
            might_print("cp: copy failed.\n");
            return 1;
        }
        offset += (uint32_t)read;
    }
    return 0;
}
