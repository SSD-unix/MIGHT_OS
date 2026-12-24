#include "vnc_server.h"
#include "../lib/socket.h"
#include "../lib/libmight.h"

#define VNC_PORT 5900

enum vnc_conn_state {
    VNC_IDLE = 0,
    VNC_WAIT_CLIENT_VER,
    VNC_WAIT_SEC_CHOICE,
    VNC_WAIT_CLIENT_INIT,
    VNC_READY
};

static int vnc_listen_fd = -1;
static int vnc_client_fd = -1;
static enum vnc_conn_state vnc_state = VNC_IDLE;

static uint8_t vnc_rx_buf[256];
static uint32_t vnc_rx_len = 0;

static uint32_t vnc_send_row = 0;
static uint32_t vnc_send_col = 0;
static int vnc_sending_frame = 0;
static uint32_t vnc_frame_w = 0;
static uint32_t vnc_frame_h = 0;

static void vnc_close_client(void) {
    if (vnc_client_fd >= 0) {
        close(vnc_client_fd);
        vnc_client_fd = -1;
    }
    vnc_state = VNC_IDLE;
    vnc_rx_len = 0;
    vnc_sending_frame = 0;
}

static int vnc_send_all(int fd, const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*)data;
    size_t sent = 0;
    while (sent < len) {
        int n = send(fd, p + sent, len - sent, 0);
        if (n == MIGHT_SOCKET_WOULD_BLOCK) {
            might_yield();
            continue;
        }
        if (n <= 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static void put_be16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFF);
}

static void put_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xFF);
    p[2] = (uint8_t)((v >> 8) & 0xFF);
    p[3] = (uint8_t)(v & 0xFF);
}

static uint16_t get_be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t get_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

void vnc_server_init(void) {
    if (vnc_listen_fd >= 0) return;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return;

    struct sockaddr_in addr;
    for (size_t i = 0; i < sizeof(addr); i++) ((uint8_t*)&addr)[i] = 0;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(VNC_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(fd, (const struct sockaddr*)&addr, sizeof(addr)) < 0 ||
        listen(fd, 1) < 0) {
        close(fd);
        return;
    }
    vnc_listen_fd = fd;
}

static void vnc_send_server_init(uint32_t width, uint32_t height) {
    uint8_t init_msg[32];
    for (int i = 0; i < 32; i++) init_msg[i] = 0;
    put_be16(&init_msg[0], (uint16_t)width);
    put_be16(&init_msg[2], (uint16_t)height);
    init_msg[4] = 32; /* bpp */
    init_msg[5] = 24; /* depth */
    init_msg[6] = 0;  /* big-endian = 0 (little-endian 0x00RRGGBB) */
    init_msg[7] = 1;  /* true-color = 1 */
    put_be16(&init_msg[8], 255);  /* red max */
    put_be16(&init_msg[10], 255); /* green max */
    put_be16(&init_msg[12], 255); /* blue max */
    init_msg[14] = 16; /* red shift */
    init_msg[15] = 8;  /* green shift */
    init_msg[16] = 0;  /* blue shift */
    put_be32(&init_msg[20], 8);
    const char name[8] = "MIGHT_OS";
    for (int i = 0; i < 8; i++) init_msg[24 + i] = (uint8_t)name[i];
    if (vnc_send_all(vnc_client_fd, init_msg, 32) < 0) {
        vnc_close_client();
    }
}

static void vnc_start_frame(uint32_t width, uint32_t height) {
    uint8_t hdr[16];
    hdr[0] = 0; /* FramebufferUpdate */
    hdr[1] = 0;
    put_be16(&hdr[2], 1); /* 1 rectangle */
    put_be16(&hdr[4], 0); /* x */
    put_be16(&hdr[6], 0); /* y */
    put_be16(&hdr[8], (uint16_t)width);
    put_be16(&hdr[10], (uint16_t)height);
    put_be32(&hdr[12], 0); /* encoding = Raw */
    if (vnc_send_all(vnc_client_fd, hdr, 16) < 0) {
        vnc_close_client();
        return;
    }
    vnc_frame_w = width;
    vnc_frame_h = height;
    vnc_send_row = 0;
    vnc_send_col = 0;
    vnc_sending_frame = 1;
}

static void vnc_consume_rx(uint32_t n) {
    if (n >= vnc_rx_len) {
        vnc_rx_len = 0;
        return;
    }
    for (uint32_t i = n; i < vnc_rx_len; i++) {
        vnc_rx_buf[i - n] = vnc_rx_buf[i];
    }
    vnc_rx_len -= n;
}

void vnc_server_poll(const uint32_t* fb, uint32_t width, uint32_t height) {
    if (vnc_listen_fd < 0) {
        vnc_server_init();
        if (vnc_listen_fd < 0) return;
    }

    if (vnc_client_fd < 0) {
        int cfd = accept(vnc_listen_fd, 0, 0);
        if (cfd >= 0) {
            vnc_client_fd = cfd;
            vnc_rx_len = 0;
            vnc_sending_frame = 0;
            if (vnc_send_all(vnc_client_fd, "RFB 003.008\n", 12) < 0) {
                vnc_close_client();
                return;
            }
            vnc_state = VNC_WAIT_CLIENT_VER;
        }
        return;
    }

    if (vnc_rx_len < sizeof(vnc_rx_buf)) {
        int r = recv(vnc_client_fd, vnc_rx_buf + vnc_rx_len,
                     sizeof(vnc_rx_buf) - vnc_rx_len, 0);
        if (r == 0 || (r < 0 && r != MIGHT_SOCKET_WOULD_BLOCK)) {
            vnc_close_client();
            return;
        }
        if (r > 0) vnc_rx_len += (uint32_t)r;
    }

    if (vnc_state == VNC_WAIT_CLIENT_VER) {
        if (vnc_rx_len >= 12) {
            vnc_consume_rx(12);
            const uint8_t sec[2] = { 1, 1 }; /* 1 type: None */
            if (vnc_send_all(vnc_client_fd, sec, 2) < 0) {
                vnc_close_client();
                return;
            }
            vnc_state = VNC_WAIT_SEC_CHOICE;
        }
    } else if (vnc_state == VNC_WAIT_SEC_CHOICE) {
        if (vnc_rx_len >= 1) {
            vnc_consume_rx(1);
            const uint8_t ok[4] = { 0, 0, 0, 0 };
            if (vnc_send_all(vnc_client_fd, ok, 4) < 0) {
                vnc_close_client();
                return;
            }
            vnc_state = VNC_WAIT_CLIENT_INIT;
        }
    } else if (vnc_state == VNC_WAIT_CLIENT_INIT) {
        if (vnc_rx_len >= 1) {
            vnc_consume_rx(1);
            vnc_state = VNC_READY;
            vnc_send_server_init(width, height);
        }
    } else if (vnc_state == VNC_READY) {
        while (vnc_rx_len > 0) {
            uint8_t msg = vnc_rx_buf[0];
            if (msg == 0) { /* SetPixelFormat */
                if (vnc_rx_len < 20) break;
                vnc_consume_rx(20);
            } else if (msg == 2) { /* SetEncodings */
                if (vnc_rx_len < 4) break;
                uint16_t count = get_be16(&vnc_rx_buf[2]);
                uint32_t need = 4u + (uint32_t)count * 4u;
                if (need > sizeof(vnc_rx_buf)) {
                    vnc_consume_rx(vnc_rx_len);
                    break;
                }
                if (vnc_rx_len < need) break;
                vnc_consume_rx(need);
            } else if (msg == 3) { /* FramebufferUpdateRequest */
                if (vnc_rx_len < 10) break;
                vnc_consume_rx(10);
                if (!vnc_sending_frame && fb && width > 0 && height > 0) {
                    vnc_start_frame(width, height);
                }
            } else if (msg == 4) { /* KeyEvent */
                if (vnc_rx_len < 8) break;
                vnc_consume_rx(8);
            } else if (msg == 5) { /* PointerEvent */
                if (vnc_rx_len < 6) break;
                vnc_consume_rx(6);
            } else if (msg == 6) { /* ClientCutText */
                if (vnc_rx_len < 8) break;
                uint32_t tlen = get_be32(&vnc_rx_buf[4]);
                uint32_t need = 8u + tlen;
                if (need <= sizeof(vnc_rx_buf)) {
                    if (vnc_rx_len < need) break;
                    if (tlen > 0) {
                        might_clipboard_set((const char*)&vnc_rx_buf[8], tlen);
                    }
                    vnc_consume_rx(need);
                } else {
                    vnc_consume_rx(vnc_rx_len);
                }
            } else {
                vnc_consume_rx(1);
            }
        }

        if (vnc_sending_frame && fb) {
            for (int budget = 0; budget < 8 && vnc_sending_frame; budget++) {
                uint32_t rem_pixels = vnc_frame_w - vnc_send_col;
                size_t bytes = (size_t)rem_pixels * 4u;
                if (bytes > 4096) bytes = 4096;
                const uint8_t* ptr = (const uint8_t*)&fb[vnc_send_row * vnc_frame_w + vnc_send_col];
                int n = send(vnc_client_fd, ptr, bytes, 0);
                if (n == MIGHT_SOCKET_WOULD_BLOCK) break;
                if (n <= 0) {
                    vnc_close_client();
                    break;
                }
                uint32_t px_sent = (uint32_t)n / 4u;
                vnc_send_col += px_sent;
                if (vnc_send_col >= vnc_frame_w) {
                    vnc_send_col = 0;
                    vnc_send_row++;
                    if (vnc_send_row >= vnc_frame_h) {
                        vnc_sending_frame = 0;
                    }
                }
            }
        }
    }
}
