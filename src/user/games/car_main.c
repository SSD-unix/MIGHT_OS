#include "../lib/libmight.h"
#include "car_game.h"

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
