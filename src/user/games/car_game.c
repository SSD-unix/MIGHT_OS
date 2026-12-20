#include "../lib/libmight.h"
#include "car_game.h"

#define GAME_WIDTH 640
#define GAME_HEIGHT 480
#define TRAFFIC_CARS 6

static uint32_t pixels[GAME_WIDTH * GAME_HEIGHT];
static uint32_t random_state = 0xC001D00D;

static uint32_t next_random(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void set_pixel(int x, int y, uint32_t color) {
    if (x >= 0 && x < GAME_WIDTH && y >= 0 && y < GAME_HEIGHT) {
        pixels[y * GAME_WIDTH + x] = color;
    }
}

static void fill_rect(int x, int y, int width, int height, uint32_t color) {
    if (width <= 0 || height <= 0) return;
    if (x < 0) { width += x; x = 0; }
    if (y < 0) { height += y; y = 0; }
    if (x + width > GAME_WIDTH) width = GAME_WIDTH - x;
    if (y + height > GAME_HEIGHT) height = GAME_HEIGHT - y;
    for (int py = y; py < y + height; py++) {
        for (int px = x; px < x + width; px++) {
            set_pixel(px, py, color);
        }
    }
}

struct traffic_car {
    int lane;
    int y;
};

void car_game_run(void) {
    int player_lane = 1;
    int road_offset = 0;
    struct traffic_car traffic[TRAFFIC_CARS];

    for (int i = 0; i < TRAFFIC_CARS; i++) {
        traffic[i].lane = (int)(next_random() % 3);
        traffic[i].y = -80 - i * 110;
    }

    for (;;) {
        struct might_input_event event;
        while (might_poll_input(&event) > 0) {
            if (event.type == MIGHT_INPUT_KEYBOARD) {
                if (event.code == MIGHT_KEY_ESCAPE) return;
                if (event.code == MIGHT_KEY_LEFT && player_lane > 0) player_lane--;
                if (event.code == MIGHT_KEY_RIGHT && player_lane < 2) player_lane++;
            }
        }

        fill_rect(0, 0, GAME_WIDTH, GAME_HEIGHT, 0x2E7D32);
        fill_rect(170, 0, 300, GAME_HEIGHT, 0x424242);
        fill_rect(192, 0, 256, GAME_HEIGHT, 0x555555);

        road_offset = (road_offset + 8) % 80;
        for (int y = road_offset - 80; y < GAME_HEIGHT; y += 80) {
            fill_rect(230, y, 8, 40, 0xF5F5F5);
            fill_rect(402, y, 8, 40, 0xF5F5F5);
        }

        for (int i = 0; i < TRAFFIC_CARS; i++) {
            traffic[i].y += 7;
            if (traffic[i].y > GAME_HEIGHT) {
                traffic[i].lane = (int)(next_random() % 3);
                traffic[i].y = -100;
            }

            int tx = 222 + traffic[i].lane * 86;
            fill_rect(tx, traffic[i].y, 44, 76, 0xD32F2F);
            fill_rect(tx + 8, traffic[i].y + 12, 28, 28, 0x90CAF9);
            fill_rect(tx + 6, traffic[i].y + 68, 10, 8, 0x212121);
            fill_rect(tx + 28, traffic[i].y + 68, 10, 8, 0x212121);

            int px = 222 + player_lane * 86;
            if (traffic[i].y + 76 >= 380 && traffic[i].y <= 456 &&
                traffic[i].lane == player_lane) {
                fill_rect(0, 0, GAME_WIDTH, GAME_HEIGHT, 0x7F1D1D);
            }
            (void)px;
        }

        int player_x = 222 + player_lane * 86;
        fill_rect(player_x, 380, 44, 76, 0xFBC02D);
        fill_rect(player_x + 8, 392, 28, 28, 0x263238);
        fill_rect(player_x + 6, 448, 10, 8, 0x212121);
        fill_rect(player_x + 28, 448, 10, 8, 0x212121);

        might_blit_framebuffer(pixels, GAME_WIDTH, GAME_HEIGHT);
        might_sleep(16);
    }
}
