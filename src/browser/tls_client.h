#ifndef TLS_CLIENT_H
#define TLS_CLIENT_H

#include <stddef.h>
#include <stdint.h>

int tls_client_start(int fd, const char* host);
int tls_client_handshake(void);
int tls_client_send(const void* data, size_t length);
int tls_client_recv(void* data, size_t capacity);
void tls_client_close(void);

#endif
