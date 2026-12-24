#ifndef MIGHT_USB_MOUSE_H
#define MIGHT_USB_MOUSE_H

#include <stdint.h>

void usb_mouse_init(void);
int usb_mouse_available(void);
int usb_mouse_poll(int32_t* dx, int32_t* dy, uint8_t* buttons);

#endif
