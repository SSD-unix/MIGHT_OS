#ifndef MIGHT_SOCKET_KERNEL_H
#define MIGHT_SOCKET_KERNEL_H

#include <stdint.h>

int net_socket_create(int owner, int domain, int type, int protocol);
int net_socket_bind(int owner, int fd, uint32_t address, uint16_t port);
int net_socket_listen(int owner, int fd, int backlog);
int net_socket_accept(int owner, int fd, uint32_t *address, uint16_t *port);
int net_socket_connect(int owner, int fd, uint32_t address, uint16_t port);
int net_socket_send(int owner, int fd, const void *buffer, uint32_t length);
int net_socket_recv(int owner, int fd, void *buffer, uint32_t length);
int net_socket_sendto(int owner, int fd, const void *buffer, uint32_t length,
                      uint32_t address, uint16_t port);
int net_socket_recvfrom(int owner, int fd, void *buffer, uint32_t length,
                        uint32_t *address, uint16_t *port);
int net_socket_close(int owner, int fd);
void net_socket_close_task(int task_id);
void net_socket_poll(void);
int net_resolve_ipv4(const char *hostname, uint32_t *address);

#endif
