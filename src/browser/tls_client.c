#include "tls_client.h"

int tls_client_start(int fd, const char* host) {
    (void)fd;
    (void)host;
    return -1;
}

int tls_client_handshake(void) {
    return -1;
}

int tls_client_send(const void* data, size_t length) {
    (void)data;
    (void)length;
    return -1;
}

int tls_client_recv(void* data, size_t capacity) {
    (void)data;
    (void)capacity;
    return -1;
}

void tls_client_close(void) {
}
