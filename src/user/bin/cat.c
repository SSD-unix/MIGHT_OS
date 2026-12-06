#include "../lib/libmight.h"

#define CAT_CHUNK_SIZE 4096

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: cat <file>\n");
        return 1;
    }

    struct might_file_entry info;
    if (might_get_file_info(argv[1], &info) < 0 || info.type != 1) {
        might_print("cat: unable to read file.\n");
        return 1;
    }

    char buffer[CAT_CHUNK_SIZE];
    uint32_t offset = 0;
    while (offset < info.size) {
        uint32_t amount = info.size - offset;
        if (amount > sizeof(buffer)) amount = sizeof(buffer);
        int read = might_read_file_range(argv[1], buffer, amount, offset);
        if (read <= 0 || might_write_stdout(buffer, (uint32_t)read) < 0) {
            might_print("\ncat: file read failed.\n");
            return 1;
        }
        offset += (uint32_t)read;
    }
    return 0;
}
