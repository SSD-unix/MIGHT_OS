#include "../lib/libmight.h"

int main(int argc, char** argv) {
    might_print("MIGHT Core Shell v1.0 [Non-POSIX]\n");
    might_print("Type 'help' for available system commands.\n\n");

    char cmd[128];
    while (1) {
        might_print("might-sh$ ");
        might_read_line(cmd, sizeof(cmd));

        if (cmd[0] == '\0') continue;

        if (might_strcmp(cmd, "help") == 0) {
            might_print("Available Commands:\n");
            might_print("  help      - Show this help message\n");
            might_print("  ls        - List files on MIGHT FS\n");
            might_print("  clear     - Clear screen\n");
            might_print("  info      - System info and memory stats\n");
            might_print("  time      - Show system uptime\n");
            might_print("  calc      - Run desktop calculator\n");
            might_print("  fetch     - Network/system fetch tool\n");
            might_print("  wm        - Launch/refresh Desktop WM\n");
            might_print("  RUN <name> - Launch a binary from /SYS\n");
            might_print("  exit      - Terminate shell\n");
        }
        else if (might_strcmp(cmd, "clear") == 0) {
            might_clear();
        }
        else if (might_strcmp(cmd, "info") == 0) {
            might_print("OS: MIGHT OS 1.1 Monolith\n");
            might_print("Architecture: x86-64 (Isolated Userspace Ready)\n");
            might_print("Total RAM: ");
            might_print_int(might_get_mem_mb());
            might_print(" MB\n");
        }
        else if (might_strcmp(cmd, "time") == 0) {
            uint32_t ticks = might_get_ticks();
            uint32_t secs = ticks / 30;
            might_print("Uptime: ");
            might_print_int(secs);
            might_print(" seconds (");
            might_print_int(ticks);
            might_print(" ticks)\n");
        }
        else if (might_strcmp(cmd, "ls") == 0) {
            might_spawn("LS");
        }
        else if (might_strcmp(cmd, "calc") == 0) {
            might_spawn("CALC");
        }
        else if (might_strcmp(cmd, "fetch") == 0) {
            might_spawn("FETCH");
        }
        else if (might_strcmp(cmd, "wm") == 0) {
            might_spawn("WM");
        }
        else if ((cmd[0] == 'R' || cmd[0] == 'r') &&
                 (cmd[1] == 'U' || cmd[1] == 'u') &&
                 (cmd[2] == 'N' || cmd[2] == 'n') && cmd[3] == ' ') {
            char* binary = cmd + 4;
            while (*binary == ' ') binary++;
            if (*binary) {
                if (might_spawn_with_args("RUN", binary) < 0) {
                    might_print("Unable to launch RUN.\n");
                }
            }
            else might_print("Usage: RUN <name>\n");
        }
        else if (might_strcmp(cmd, "exit") == 0) {
            might_print("Exiting shell...\n");
            break;
        }
        else {
            // Try to spawn as external binary
            might_print("Executing: ");
            might_print(cmd);
            might_print("\n");
            if (might_spawn(cmd) < 0) {
                might_print("Command not recognized: ");
                might_print(cmd);
                might_print("\n");
            }
        }
    }

    return 0;
}
