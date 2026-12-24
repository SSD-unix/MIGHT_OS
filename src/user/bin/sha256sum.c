#include "../lib/libmight.h"
#include "../../lib/sha256.h"

#define SHA_CHUNK_SIZE 4096

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: sha256sum <file>\n");
        return 1;
    }

    struct might_file_entry info;
    if (might_get_file_info(argv[1], &info) < 0 || info.type != 1) {
        might_print("sha256sum: unable to read file.\n");
        return 1;
    }

    sha256_ctx_t ctx;
    sha256_init(&ctx);

    uint8_t buf[SHA_CHUNK_SIZE];
    uint32_t offset = 0;
    while (offset < info.size) {
        uint32_t amount = info.size - offset;
        if (amount > sizeof(buf)) amount = sizeof(buf);
        int read = might_read_file_range(argv[1], buf, amount, offset);
        if (read <= 0) {
            might_print("sha256sum: file read failed.\n");
            return 1;
        }
        sha256_update(&ctx, buf, (uint32_t)read);
        offset += (uint32_t)read;
    }

    uint8_t digest[SHA256_DIGEST_SIZE];
    sha256_final(&ctx, digest);

    static const char hex[] = "0123456789abcdef";
    char out[SHA256_DIGEST_SIZE * 2 + 1];
    for (int i = 0; i < SHA256_DIGEST_SIZE; i++) {
        out[i * 2] = hex[(digest[i] >> 4) & 0xF];
        out[i * 2 + 1] = hex[digest[i] & 0xF];
    }
    out[SHA256_DIGEST_SIZE * 2] = '\0';

    might_print(out);
    might_print("  ");
    might_print(argv[1]);
    might_print("\n");
    return 0;
}
