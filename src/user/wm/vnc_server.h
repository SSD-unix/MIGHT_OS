#ifndef MIGHT_VNC_SERVER_H
#define MIGHT_VNC_SERVER_H

#include <stdint.h>

void vnc_server_init(void);
void vnc_server_poll(const uint32_t* fb, uint32_t width, uint32_t height);

#endif
