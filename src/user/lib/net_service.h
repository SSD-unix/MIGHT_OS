#ifndef MIGHT_NET_SERVICE_H
#define MIGHT_NET_SERVICE_H

#include "libmight.h"
#include "../../common_net.h"

static inline int might_net_send_frame(const void *frame, uint32_t length) {
    return (int)might_syscall(SYS_NET_FRAME_SEND, (uint64_t)frame, length, 0, 0, 0);
}

static inline int might_net_receive_frame(void *frame, uint32_t capacity) {
    return (int)might_syscall(SYS_NET_FRAME_RECEIVE, (uint64_t)frame, capacity, 0, 0, 0);
}

static inline int might_net_get_mac(uint8_t mac[6]) {
    return (int)might_syscall(SYS_NET_GET_MAC, (uint64_t)mac, 6, 0, 0, 0);
}

static inline int might_net_rpc_get(struct might_net_rpc *request) {
    return (int)might_syscall(SYS_NET_RPC_GET, (uint64_t)request, sizeof(*request), 0, 0, 0);
}

static inline int might_net_rpc_complete(const struct might_net_rpc *request) {
    return (int)might_syscall(SYS_NET_RPC_COMPLETE, (uint64_t)request, sizeof(*request), 0, 0, 0);
}

#endif
