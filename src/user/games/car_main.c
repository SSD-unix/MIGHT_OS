#include "../lib/libmight.h"
#include "car_game.h"

#define MAX_W 1366
#define MAX_H 768

static uint32_t standalone_fb[MAX_W * MAX_H];

void car_game_run(void) {
    uint64_t sz = might_get_screen_size();
    uint32_t w = (uint32_t)(sz >> 32);
    uint32_t h = (uint32_t)(sz & 0xFFFFFFFFu);
    if (w == 0 || h == 0 || w > MAX_W || h > MAX_H) { w = 800; h = 600; }
    car_game_init();
    struct might_input_event ev;
    for (;;) {
        while (might_poll_input(&ev) > 0) {
            if (ev.type == MIGHT_INPUT_KEYBOARD) {
                if (ev.code == MIGHT_KEY_ESCAPE || ev.code == 'q' || ev.code == 'Q') return;
                car_game_handle_key(ev.code);
            }
        }
        car_game_tick(might_get_ticks());
        car_game_render(standalone_fb, w, h, 0, 0, w, h);
        might_blit_framebuffer(standalone_fb, w, h);
        might_yield();
    }
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    if (might_claim_display() < 0) {
        might_print("Unable to claim display for the car game.\n");
        return 1;
    }

    car_game_run();
    might_release_display();
    return 0;
}
