#include "../lib/libmight.h"
#include "../lib/lang.h"

#define EDITOR_BUF_SIZE 8192

static char text_buf[EDITOR_BUF_SIZE];
static uint32_t text_len = 0;
static char file_path[128] = "/UNTITLED.TXT";

int main(int argc, char** argv) {
    if (argc > 1 && argv[1] && argv[1][0]) {
        uint32_t i = 0;
        for (; i + 1 < sizeof(file_path) && argv[1][i]; i++) {
            file_path[i] = argv[1][i];
        }
        file_path[i] = '\0';

        struct might_file_entry info;
        if (might_get_file_info(file_path, &info) == 0 && info.type == 1) {
            uint32_t to_read = info.size < EDITOR_BUF_SIZE - 1 ? info.size : EDITOR_BUF_SIZE - 1;
            int r = might_read_file_range(file_path, text_buf, to_read, 0);
            if (r > 0) text_len = (uint32_t)r;
        }
    }
    text_buf[text_len] = '\0';

    might_print(tr(TR_EDITOR));
    might_print(": ");
    might_print(file_path);
    might_print(" (Ctrl+S save, Ctrl+C copy, Ctrl+V paste, Esc exit)\n");

    struct might_input_event ev;
    for (;;) {
        if (might_poll_input(&ev) <= 0) {
            might_yield();
            continue;
        }
        if (ev.type != MIGHT_INPUT_KEYBOARD) continue;

        if (ev.code == MIGHT_KEY_ESCAPE) {
            break;
        } else if ((ev.modifiers & MIGHT_MOD_CTRL) && (ev.code == 's' || ev.code == 'S')) {
            might_write_file(file_path, text_buf);
            might_print("[Saved]\n");
        } else if ((ev.modifiers & MIGHT_MOD_CTRL) && (ev.code == 'c' || ev.code == 'C')) {
            if (text_len > 0) {
                might_clipboard_set(text_buf, text_len);
                might_print("[");
                might_print(tr(TR_CLIPBOARD_COPIED));
                might_print("]\n");
            }
        } else if ((ev.modifiers & MIGHT_MOD_CTRL) && (ev.code == 'v' || ev.code == 'V')) {
            char clip[512];
            int n = might_clipboard_get(clip, sizeof(clip));
            for (int i = 0; i < n && text_len + 1 < EDITOR_BUF_SIZE; i++) {
                text_buf[text_len++] = clip[i];
            }
            text_buf[text_len] = '\0';
        } else if (ev.code == MIGHT_KEY_BACKSPACE) {
            if (text_len > 0) {
                text_buf[--text_len] = '\0';
            }
        } else if (ev.code == MIGHT_KEY_ENTER) {
            if (text_len + 1 < EDITOR_BUF_SIZE) {
                text_buf[text_len++] = '\n';
                text_buf[text_len] = '\0';
            }
        } else if (ev.code >= 32 && ev.code < 127) {
            if (text_len + 1 < EDITOR_BUF_SIZE) {
                text_buf[text_len++] = (char)ev.code;
                text_buf[text_len] = '\0';
            }
        }
    }
    return 0;
}
