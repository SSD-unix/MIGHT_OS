#include "../lib/libmight.h"

int main(int argc, char** argv) {
    might_print("  __  __ _____ _____ _    _ _______ \n");
    might_print(" |  \\/  |_   _/ ____| |  | |__   __|\n");
    might_print(" | \\  / | | || |  __| |__| |  | |   \n");
    might_print(" | |\\/| | | || | |_ |  __  |  | |   \n");
    might_print(" | |  | |_| || |__| | |  | |  | |   \n");
    might_print(" |_|  |_|_____\\_____|_|  |_|  |_|   \n\n");

    might_print("OS:        MIGHT OS Monolith v1.1\n");
    might_print("Kernel:    x86-64 Custom Ring 0/Ring 3\n");
    might_print("Userspace: Non-POSIX Lightweight libc (libmight)\n");
    might_print("WM:        Decoupled Window Manager Binary\n");
    might_print("Memory:    ");
    might_print_int(might_get_mem_mb());
    might_print(" MB RAM\n");
    might_print("Ticks:     ");
    might_print_int(might_get_ticks());
    might_print("\n");

    return 0;
}
