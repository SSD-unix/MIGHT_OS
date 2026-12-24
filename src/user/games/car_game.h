#ifndef CAR_GAME_H
#define CAR_GAME_H

#include <stdint.h>

void car_game_run(void);
void car_game_init(void);
void car_game_handle_key(int32_t code);
void car_game_tick(uint32_t ticks);
void car_game_render(uint32_t* dst, uint32_t dst_w, uint32_t dst_h,
                     int32_t vx, int32_t vy, uint32_t vw, uint32_t vh);

#endif
