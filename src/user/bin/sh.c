#include "../lib/libmight.h"

#define SHELL_PATH_SIZE 64

static int is_space(char value) {
    return value == ' ' || value == '\t';
}

static int command_equals(const char* left, const char* right) {
    while (*left && *right) {
        char a = *left++;
        char b = *right++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return *left == '\0' && *right == '\0';
}

static int has_separator(const char* path) {
    while (*path) {
        if (*path++ == '/') return 1;
    }
    return 0;
}

static int normalize_path(const char* cwd, const char* path, char output[SHELL_PATH_SIZE]) {
    char combined[SHELL_PATH_SIZE * 2];
    uint32_t length = 0;
    if (!path || !path[0]) return 0;

    if (path[0] != '/') {
        for (uint32_t i = 0; cwd[i]; i++) {
            if (length >= sizeof(combined) - 1) return 0;
            combined[length++] = cwd[i];
        }
        if (length > 1) combined[length++] = '/';
    }
    for (uint32_t i = 0; path[i]; i++) {
        if (length >= sizeof(combined) - 1) return 0;
        combined[length++] = path[i];
    }
    combined[length] = '\0';

    uint32_t out = 0;
    output[out++] = '/';
    uint32_t pos = 0;
    while (pos < length) {
        while (combined[pos] == '/') pos++;
        if (pos >= length) break;
        uint32_t start = pos;
        while (pos < length && combined[pos] != '/') pos++;
        uint32_t component_length = pos - start;
        if (component_length == 1 && combined[start] == '.') continue;
        if (component_length == 2 && combined[start] == '.' && combined[start + 1] == '.') {
            if (out > 1) {
                if (output[out - 1] == '/') out--;
                while (out > 1 && output[out - 1] != '/') out--;
                if (out > 1) out--;
            }
            continue;
        }
        if (!component_length || component_length > 15) return 0;
        if (out > 1) {
            if (out >= SHELL_PATH_SIZE - 1) return 0;
            output[out++] = '/';
        }
        if (out + component_length >= SHELL_PATH_SIZE) return 0;
        for (uint32_t i = 0; i < component_length; i++) {
            char value = combined[start + i];
            output[out++] = value >= 'a' && value <= 'z' ? value - ('a' - 'A') : value;
        }
    }
    output[out] = '\0';
    return 1;
}

static int is_executable_file(char* path) {
    struct might_file_entry info;
    if (might_get_file_info(path, &info) < 0 || info.type != 1 || info.size < 4) {
        uint32_t length = 0;
        while (path[length]) length++;
        if (length < 4 || path[length - 4] != '.' || path[length - 3] != 'E' ||
            path[length - 2] != 'L' || path[length - 1] != 'F') return 0;
        path[length - 4] = '\0';
        if (might_get_file_info(path, &info) < 0 || info.type != 1 || info.size < 4) return 0;
    }
    char magic[4];
    if (might_read_file_range(path, magic, sizeof(magic), 0) != sizeof(magic) ||
        (unsigned char)magic[0] != 0x7F || magic[1] != 'E' ||
        magic[2] != 'L' || magic[3] != 'F') return 0;
    return 1;
}

static int resolve_executable(const char* cwd, const char* name,
                              char output[SHELL_PATH_SIZE]) {
    if (!name || !name[0]) return 0;
    if (name[0] == '/') {
        return normalize_path(cwd, name, output) && is_executable_file(output);
    }

    if (!normalize_path(cwd, name, output)) return 0;
    if (is_executable_file(output)) return 1;
    if (has_separator(name)) {
        if (!normalize_path("/", name, output)) return 0;
        return is_executable_file(output);
    }

    if (!normalize_path("/", name, output)) return 0;
    if (is_executable_file(output)) return 1;
    if (!normalize_path("/SYS", name, output)) return 0;
    return is_executable_file(output);
}

static char* next_token(char** input) {
    while (is_space(**input)) (*input)++;
    if (!**input) return 0;
    char* token = *input;
    while (**input && !is_space(**input)) (*input)++;
    if (**input) *(*input)++ = '\0';
    return token;
}

static int append_text(char* output, uint32_t capacity, uint32_t* length, const char* text) {
    for (uint32_t i = 0; text[i]; i++) {
        if (*length + 1 >= capacity) return 0;
        output[(*length)++] = text[i];
    }
    output[*length] = '\0';
    return 1;
}

static int launch_program(const char* name, const char* arguments);

static int launch_with_paths(const char* name, const char* first, const char* second) {
    char arguments[SHELL_PATH_SIZE];
    uint32_t length = 0;
    arguments[0] = '\0';
    if (first && !append_text(arguments, sizeof(arguments), &length, first)) return -1;
    if (second) {
        if (length && !append_text(arguments, sizeof(arguments), &length, " ")) return -1;
        if (!append_text(arguments, sizeof(arguments), &length, second)) return -1;
    }
    return launch_program(name, length ? arguments : 0);
}

static int prepare_run_arguments(const char* cwd, const char* executable, char* input,
                                char output[SHELL_PATH_SIZE], const char** arguments) {
    int single_path = command_equals(executable, "LS") || command_equals(executable, "CAT") ||
                      command_equals(executable, "RM") || command_equals(executable, "MKDIR") ||
                      command_equals(executable, "TOUCH");
    int double_path = command_equals(executable, "CP") || command_equals(executable, "MV");
    if (!single_path && !double_path) {
        *arguments = input && *input ? input : 0;
        return 1;
    }

    char* cursor = input ? input : "";
    char* first = next_token(&cursor);
    char* second = double_path ? next_token(&cursor) : 0;
    char* extra = next_token(&cursor);
    if (single_path && !first && command_equals(executable, "LS")) {
        *arguments = cwd;
        return 1;
    }
    if (!first || (double_path && !second) || extra) {
        might_print("Usage: RUN ");
        might_print(executable);
        might_print(double_path ? " <source> <destination>\n" : " <path>\n");
        return 0;
    }

    char first_path[SHELL_PATH_SIZE];
    char second_path[SHELL_PATH_SIZE];
    if (!normalize_path(cwd, first, first_path) ||
        (double_path && !normalize_path(cwd, second, second_path))) {
        might_print("RUN: path is too long or invalid.\n");
        return 0;
    }
    uint32_t length = 0;
    output[0] = '\0';
    if (!append_text(output, SHELL_PATH_SIZE, &length, first_path)) return 0;
    if (double_path &&
        (!append_text(output, SHELL_PATH_SIZE, &length, " ") ||
         !append_text(output, SHELL_PATH_SIZE, &length, second_path))) {
        might_print("RUN: path arguments are too long.\n");
        return 0;
    }
    *arguments = output;
    return 1;
}

static void report_launch_failure(const char* name) {
    might_print("Unable to run ");
    might_print(name);
    might_print(".\n");
}

static int launch_program(const char* name, const char* arguments) {
    return arguments && arguments[0] ?
           might_spawn_with_args(name, arguments) : might_spawn(name);
}

static int prepare_wget_arguments(const char* cwd, const char* input,
                                  char output[256]) {
    uint32_t length = 0;
    output[0] = '\0';
    if (!append_text(output, 256, &length, "--cwd ") ||
        !append_text(output, 256, &length, cwd)) {
        return 0;
    }
    if (input && input[0] &&
        (!append_text(output, 256, &length, " ") ||
         !append_text(output, 256, &length, input))) {
        return 0;
    }
    return 1;
}

int main(int argc, char** argv) {
    char cwd[SHELL_PATH_SIZE] = "/";
    char line[128];
    (void)argc;
    (void)argv;

    might_print("MIGHT Core Shell v1.0 [Non-POSIX]\n");
    might_print("Type 'help' for available system commands.\n\n");

    while (1) {
        might_print("might-sh:");
        might_print(cwd);
        might_print("$ ");
        might_read_line(line, sizeof(line));

        char* cursor = line;
        char* command = next_token(&cursor);
        if (!command) continue;

        if (command_equals(command, "help")) {
            might_print("Commands: help, cd, pwd, ls, cat, rm, mkdir, touch, cp, mv, clear\n");
            might_print("Desktop: calc, fetch, wget, wm, about, files, setwallpaper, RUN, exit\n");
        } else if (command_equals(command, "pwd")) {
            might_print(cwd);
            might_print("\n");
        } else if (command_equals(command, "cd")) {
            char* argument = next_token(&cursor);
            char target[SHELL_PATH_SIZE];
            struct might_file_entry info;
            if (!argument || !normalize_path(cwd, argument, target) ||
                might_get_file_info(target, &info) < 0 || info.type != 2) {
                might_print("cd: directory not found or invalid path.\n");
            } else {
                uint32_t i = 0;
                do {
                    cwd[i] = target[i];
                } while (target[i++]);
            }
        } else if (command_equals(command, "ls")) {
            char* argument = next_token(&cursor);
            char target[SHELL_PATH_SIZE];
            if (!argument) {
                launch_with_paths("LS", cwd, 0);
            } else if (!normalize_path(cwd, argument, target)) {
                might_print("ls: invalid path.\n");
            } else if (launch_with_paths("LS", target, 0) < 0) {
                report_launch_failure("LS");
            }
        } else if (command_equals(command, "cat") || command_equals(command, "rm") ||
                   command_equals(command, "mkdir") || command_equals(command, "touch")) {
            char* argument = next_token(&cursor);
            char target[SHELL_PATH_SIZE];
            const char* binary = command_equals(command, "cat") ? "CAT" :
                                 command_equals(command, "rm") ? "RM" :
                                 command_equals(command, "mkdir") ? "MKDIR" : "TOUCH";
            if (!argument || !normalize_path(cwd, argument, target)) {
                might_print("Usage: ");
                might_print(command);
                might_print(" <path>\n");
            } else if (launch_with_paths(binary, target, 0) < 0) {
                report_launch_failure(binary);
            }
        } else if (command_equals(command, "cp") || command_equals(command, "mv")) {
            char* source_arg = next_token(&cursor);
            char* destination_arg = next_token(&cursor);
            char source[SHELL_PATH_SIZE];
            char destination[SHELL_PATH_SIZE];
            const char* binary = command_equals(command, "cp") ? "CP" : "MV";
            if (!source_arg || !destination_arg ||
                !normalize_path(cwd, source_arg, source) ||
                !normalize_path(cwd, destination_arg, destination)) {
                might_print("Usage: ");
                might_print(command);
                might_print(" <source> <destination>\n");
            } else if (launch_with_paths(binary, source, destination) < 0) {
                report_launch_failure(binary);
            }
        } else if (command_equals(command, "clear")) {
            if (might_spawn("CLEAR") < 0) report_launch_failure("CLEAR");
        } else if (command_equals(command, "info")) {
            struct might_mem_info memory;
            might_print("OS: MIGHT OS 1.1 Monolith\nArchitecture: x86_64 Monolithic\n");
            if (might_get_mem_info(&memory) == 0) {
                might_print("RAM: ");
                might_print_int(memory.used_mb);
                might_print(" MB used / ");
                might_print_int(memory.total_mb);
                might_print(" MB total\n");
            }
        } else if (command_equals(command, "time")) {
            uint32_t ticks = might_get_ticks();
            might_print("Uptime: ");
            might_print_int(ticks / 30);
            might_print(" seconds (");
            might_print_int(ticks);
            might_print(" ticks)\n");
        } else if (command_equals(command, "calc") || command_equals(command, "calculator")) {
            if (might_spawn("CALC") < 0) report_launch_failure("CALC");
        } else if (command_equals(command, "fetch")) {
            if (might_spawn("FETCH") < 0) report_launch_failure("FETCH");
        } else if (command_equals(command, "wm")) {
            if (might_spawn("WM") < 0) report_launch_failure("WM");
        } else if (command_equals(command, "about")) {
            if (might_spawn("ABOUT") < 0) report_launch_failure("ABOUT");
        } else if (command_equals(command, "files")) {
            if (might_spawn("FM") < 0) report_launch_failure("FM");
        } else if (command_equals(command, "setwallpaper")) {
            char* argument = next_token(&cursor);
            char target[SHELL_PATH_SIZE];
            if (!argument) {
                might_print("Usage: setwallpaper <name|path>\n");
            } else if (argument[0] != '/' && !command_equals(argument, "newyork") &&
                       !command_equals(argument, "yerevan") &&
                       !command_equals(argument, "shanghai") &&
                       !command_equals(argument, "moscow")) {
                if (!normalize_path(cwd, argument, target) || might_set_wallpaper(target) < 0)
                    might_print("Unable to set wallpaper.\n");
                else
                    might_print("Wallpaper updated.\n");
            } else if (might_set_wallpaper(argument) < 0) {
                might_print("Unable to set wallpaper.\n");
            } else {
                might_print("Wallpaper updated.\n");
            }
        } else if (command_equals(command, "run")) {
            char* binary = next_token(&cursor);
            while (is_space(*cursor)) cursor++;
            char target[SHELL_PATH_SIZE];
            if (!binary) {
                might_print("Usage: RUN <binary>\n");
            } else if (!resolve_executable(cwd, binary, target)) {
                might_print("RUN: executable not found: ");
                might_print(binary);
                might_print("\n");
            } else {
                char resolved_arguments[SHELL_PATH_SIZE];
                const char* child_arguments;
                const char* executable = target;
                for (const char* p = target; *p; p++)
                    if (*p == '/') executable = p + 1;
                if (!prepare_run_arguments(cwd, executable, cursor, resolved_arguments,
                                           &child_arguments)) continue;
                char wget_arguments[256];
                if (command_equals(executable, "WGET")) {
                    if (!prepare_wget_arguments(cwd, child_arguments, wget_arguments)) {
                        might_print("WGET: arguments are too long.\n");
                        continue;
                    }
                    child_arguments = wget_arguments;
                }
                if (launch_program(target, child_arguments) < 0)
                    report_launch_failure(binary);
            }
        } else if (command_equals(command, "exit")) {
            might_print("Exiting shell...\n");
            break;
        } else {
            char* arguments = cursor;
            while (is_space(*arguments)) arguments++;
            char target[SHELL_PATH_SIZE];
            if (!resolve_executable(cwd, command, target)) {
                might_print("Command not found: ");
                might_print(command);
                might_print("\n");
            } else {
                char wget_arguments[256];
                const char* child_arguments = *arguments ? arguments : 0;
                if (command_equals(command, "WGET")) {
                    if (!prepare_wget_arguments(cwd, child_arguments, wget_arguments)) {
                        might_print("WGET: arguments are too long.\n");
                        continue;
                    }
                    child_arguments = wget_arguments;
                }
                if (launch_program(target, child_arguments) < 0) {
                    report_launch_failure(command);
                }
            }
        }
    }
    return 0;
}
