#include "../lib/libmight.h"

#define WC_CHUNK_SIZE 4096

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: wc <file>\n");
        return 1;
    }

    struct might_file_entry info;
    if (might_get_file_info(argv[1], &info) < 0 || info.type != 1) {
        might_print("wc: unable to read file.\n");
        return 1;
    }

    char buffer[WC_CHUNK_SIZE];
    uint32_t offset = 0;
    uint32_t lines = 0;
    uint32_t words = 0;
    uint32_t bytes = 0;
    int in_word = 0;

    while (offset < info.size) {
        uint32_t amount = info.size - offset;
        if (amount > sizeof(buffer)) amount = sizeof(buffer);
        int read = might_read_file_range(argv[1], buffer, amount, offset);
        if (read <= 0) {
            might_print("wc: file read failed.\n");
            return 1;
        }
        bytes += (uint32_t)read;
        for (int i = 0; i < read; i++) {
            char c = buffer[i];
            if (c == '\n') lines++;
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                in_word = 0;
            } else if (!in_word) {
                in_word = 1;
                words++;
            }
        }
        offset += (uint32_t)read;
    }

    might_print_int((int)lines);
    might_print(" ");
    might_print_int((int)words);
    might_print(" ");
    might_print_int((int)bytes);
    might_print(" ");
    might_print(argv[1]);
    might_print("\n");
    return 0;
}
