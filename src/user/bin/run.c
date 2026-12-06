#include "../lib/libmight.h"

#define RUN_PATH_SIZE 64

static int is_space(char value) {
    return value == ' ' || value == '\t';
}

static int has_separator(const char* path) {
    while (*path) {
        char value = *path++;
        if (value == '/' || value == '\\') return 1;
    }
    return 0;
}

static int append_path(char* output, uint32_t* length, const char* prefix,
                       const char* name) {
    uint32_t position = 0;
    while (prefix[position]) {
        if (*length + 1 >= RUN_PATH_SIZE) return 0;
        output[(*length)++] = prefix[position++];
    }
    position = 0;
    while (name[position]) {
        if (*length + 1 >= RUN_PATH_SIZE) return 0;
        char value = name[position++];
        output[(*length)++] = value >= 'a' && value <= 'z' ? value - ('a' - 'A') : value;
    }
    output[*length] = '\0';
    return 1;
}

static int normalize_root_path(const char* input, char output[RUN_PATH_SIZE]) {
    char combined[RUN_PATH_SIZE * 2];
    uint32_t length = 0;
    if (input[0] != '/') combined[length++] = '/';
    for (uint32_t i = 0; input[i]; i++) {
        if (length >= sizeof(combined) - 1) return 0;
        combined[length++] = input[i];
    }
    combined[length] = '\0';

    uint32_t out = 0;
    output[out++] = '/';
    uint32_t position = 0;
    while (position < length) {
        while (combined[position] == '/') position++;
        if (position >= length) break;
        uint32_t start = position;
        while (position < length && combined[position] != '/') position++;
        uint32_t component_length = position - start;
        if (component_length == 1 && combined[start] == '.') continue;
        if (component_length == 2 && combined[start] == '.' && combined[start + 1] == '.') {
            if (out > 1) {
                while (out > 1 && output[out - 1] != '/') out--;
                if (out > 1) out--;
            }
            continue;
        }
        if (component_length > 15) return 0;
        if (out > 1) {
            if (out >= RUN_PATH_SIZE - 1) return 0;
            output[out++] = '/';
        }
        if (out + component_length >= RUN_PATH_SIZE) return 0;
        for (uint32_t i = 0; i < component_length; i++) {
            char value = combined[start + i];
            output[out++] = value >= 'a' && value <= 'z' ? value - ('a' - 'A') : value;
        }
    }
    output[out] = '\0';
    return 1;
}

static int is_elf_file(const char* path) {
    struct might_file_entry info;
    if (might_get_file_info(path, &info) < 0 || info.type != 1 || info.size < 4) return 0;
    char magic[4];
    return might_read_file_range(path, magic, sizeof(magic), 0) == sizeof(magic) &&
           (unsigned char)magic[0] == 0x7F && magic[1] == 'E' &&
           magic[2] == 'L' && magic[3] == 'F';
}

static int strip_elf_extension(char* path) {
    uint32_t length = 0;
    while (path[length]) length++;
    if (length < 4) return 0;
    if (path[length - 4] != '.' || path[length - 3] != 'E' ||
        path[length - 2] != 'L' || path[length - 1] != 'F') return 0;
    path[length - 4] = '\0';
    return 1;
}

static int try_path(char* path, const char* arguments) {
    if (!is_elf_file(path) && (!strip_elf_extension(path) || !is_elf_file(path))) return 0;
    int result = arguments && arguments[0] ?
                 might_spawn_with_args(path, arguments) : might_spawn(path);
    if (result < 0) {
        might_print("RUN: unable to launch ");
        might_print(path);
        might_print(" (not an ELF64 program or no process slot available).\n");
        return -1;
    }
    return 1;
}

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: RUN <name_or_path> [arguments...]\n");
        return 1;
    }

    char* input = argv[1];
    while (is_space(*input)) input++;
    char* name = input;
    while (*input && !is_space(*input)) input++;
    char* arguments = 0;
    if (*input) {
        *input++ = '\0';
        while (is_space(*input)) input++;
        if (*input) arguments = input;
    }

    if (!*name) {
        might_print("Usage: RUN <name_or_path> [arguments...]\n");
        return 1;
    }

    char candidate[RUN_PATH_SIZE];
    uint32_t length = 0;
    if (name[0] == '/') {
        if (!normalize_root_path(name, candidate)) {
            might_print("RUN: path is too long.\n");
            return 1;
        }
        int result = try_path(candidate, arguments);
        if (result != 0) return result < 0;
    } else if (*name) {
        if (name[0] == '.' || name[0] == '\\' || has_separator(name)) {
            if (!normalize_root_path(name, candidate)) {
                might_print("RUN: path is too long.\n");
                return 1;
            }
            int result = try_path(candidate, arguments);
            if (result != 0) return result < 0;
        } else {
            if (!append_path(candidate, &length, "/", name)) {
                might_print("RUN: path is too long.\n");
                return 1;
            }
            int result = try_path(candidate, arguments);
            if (result != 0) return result < 0;

            length = 0;
            if (!append_path(candidate, &length, "/SYS/", name)) {
                might_print("RUN: path is too long.\n");
                return 1;
            }
            result = try_path(candidate, arguments);
            if (result != 0) return result < 0;
        }
    }

    might_print("RUN: executable not found or is not ELF64: ");
    might_print(name);
    might_print("\n");
    return 1;
}
