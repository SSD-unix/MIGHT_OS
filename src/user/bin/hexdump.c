#include "../lib/libmight.h"

#define HEX_CHUNK_SIZE 4096

static void print_hex_byte(uint8_t b) {
    static const char hex[] = "0123456789abcdef";
    char out[3];
    out[0] = hex[(b >> 4) & 0xF];
    out[1] = hex[b & 0xF];
    out[2] = '\0';
    might_print(out);
}

static void print_hex32(uint32_t v) {
    static const char hex[] = "0123456789abcdef";
    char out[9];
    for (int i = 0; i < 8; i++) {
        out[i] = hex[(v >> ((7 - i) * 4)) & 0xF];
    }
    out[8] = '\0';
    might_print(out);
}

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: hexdump <file>\n");
        return 1;
    }

    struct might_file_entry info;
    if (might_get_file_info(argv[1], &info) < 0 || info.type != 1) {
        might_print("hexdump: unable to read file.\n");
        return 1;
    }

    uint8_t buf[HEX_CHUNK_SIZE];
    uint32_t offset = 0;
    while (offset < info.size) {
        uint32_t amount = info.size - offset;
        if (amount > sizeof(buf)) amount = sizeof(buf);
        int read = might_read_file_range(argv[1], buf, amount, offset);
        if (read <= 0) {
            might_print("hexdump: file read failed.\n");
            return 1;
        }
        for (int pos = 0; pos < read; pos += 16) {
            print_hex32(offset + (uint32_t)pos);
            might_print("  ");
            int line_len = read - pos;
            if (line_len > 16) line_len = 16;
            for (int i = 0; i < 16; i++) {
                if (i < line_len) {
                    print_hex_byte(buf[pos + i]);
                } else {
                    might_print("  ");
                }
                might_print(i == 7 ? "  " : " ");
            }
            might_print(" |");
            for (int i = 0; i < line_len; i++) {
                char c = (char)buf[pos + i];
                char ch[2] = { (c >= 32 && c < 127) ? c : '.', '\0' };
                might_print(ch);
            }
            might_print("|\n");
        }
        offset += (uint32_t)read;
    }
    return 0;
}
