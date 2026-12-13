#ifndef MIGHT_COMMON_NET_H
#define MIGHT_COMMON_NET_H

#include <stdint.h>

#define MIGHT_NET_RPC_DATA_CAPACITY 8192

enum might_net_rpc_operation {
    MIGHT_NET_RPC_SOCKET = 1,
    MIGHT_NET_RPC_BIND,
    MIGHT_NET_RPC_CONNECT,
    MIGHT_NET_RPC_LISTEN,
    MIGHT_NET_RPC_ACCEPT,
    MIGHT_NET_RPC_SEND,
    MIGHT_NET_RPC_RECV,
    MIGHT_NET_RPC_SENDTO,
    MIGHT_NET_RPC_RECVFROM,
    MIGHT_NET_RPC_CLOSE,
    MIGHT_NET_RPC_DNS_LOOKUP,
    MIGHT_NET_RPC_CLEANUP_OWNER
};

struct might_net_rpc {
    uint32_t request_id;
    uint32_t owner_task_id;
    uint32_t operation;
    int32_t fd;
    int32_t domain;
    int32_t type;
    int32_t protocol;
    int32_t backlog;
    int32_t result;
    uint32_t address;
    uint16_t port;
    uint16_t reserved;
    uint32_t length;
    uint32_t response_length;
    uint8_t data[MIGHT_NET_RPC_DATA_CAPACITY];
};

struct in_addr {
    uint32_t s_addr;
};

struct sockaddr {
    uint16_t sa_family;
    char sa_data[14];
};

struct sockaddr_in {
    uint16_t sin_family;
    uint16_t sin_port;
    struct in_addr sin_addr;
    uint8_t sin_zero[8];
};

#endif
