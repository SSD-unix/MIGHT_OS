#include "../lib/libmight.h"

#define INIT_MAX_PROCESSES 16
#define INIT_RETRY_INTERVAL_MS 2000
#define INIT_CHECK_INTERVAL_MS 1000

static int process_is_running(const char *name) {
    struct might_process_info processes[INIT_MAX_PROCESSES];
    int count = might_get_tasks(processes, INIT_MAX_PROCESSES);
    if (count < 0 || count > INIT_MAX_PROCESSES) return -1;

    for (int i = 0; i < count; i++) {
        struct might_process_info* process = &processes[i];
        int terminated = 0;
        process->name[sizeof(process->name) - 1] = '\0';
        for (uint32_t j = 0; j < sizeof(process->name); j++) {
            if (!process->name[j]) {
                terminated = 1;
                break;
            }
        }
        if (!terminated || process->pid >= INIT_MAX_PROCESSES ||
            (process->state != MIGHT_TASK_READY && process->state != MIGHT_TASK_RUNNING)) {
            return -1;
        }
        if (might_strcmp(process->name, name) == 0) return 1;
    }
    return 0;
}

static int start_window_manager(void) {
    if (might_spawn("WM") == 0) return 0;
    might_print("[INIT] Unable to start /SYS/WM; retrying.\n");
    return -1;
}

static int start_network_service(void) {
    if (might_spawn("NETD") == 0) return 0;
    might_print("[INIT] Unable to start /SYS/NETD; retrying.\n");
    return -1;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    might_print("[INIT] System supervisor started.\n");
    start_network_service();
    start_window_manager();

    for (;;) {
        might_sleep(INIT_CHECK_INTERVAL_MS);
        int network_running = process_is_running("/SYS/NETD");
        int window_manager_running = process_is_running("/SYS/WM");
        if (network_running < 0 || window_manager_running < 0) {
            might_print("[INIT] Process snapshot unavailable; retrying.\n");
            might_sleep(INIT_RETRY_INTERVAL_MS);
            continue;
        }
        if (!network_running) {
            might_print("[INIT] Network service exited; restarting.\n");
            if (start_network_service() < 0) might_sleep(INIT_RETRY_INTERVAL_MS);
        }
        if (!window_manager_running) {
            might_print("[INIT] Window Manager exited; restarting.\n");
            if (start_window_manager() < 0) might_sleep(INIT_RETRY_INTERVAL_MS);
        }
    }
}
