#include "../lib/libmight.h"
#include "../lib/net_service.h"
#include "../../net/net_stack.h"
#include "../../net/socket_kernel.h"

static void dispatch_request(struct might_net_rpc *request) {
    switch (request->operation) {
        case MIGHT_NET_RPC_SOCKET:
            request->result = net_socket_create((int)request->owner_task_id,
                                                request->domain, request->type,
                                                request->protocol);
            break;
        case MIGHT_NET_RPC_BIND:
            request->result = net_socket_bind((int)request->owner_task_id,
                                              request->fd, request->address,
                                              request->port);
            break;
        case MIGHT_NET_RPC_CONNECT:
            request->result = net_socket_connect((int)request->owner_task_id,
                                                 request->fd, request->address,
                                                 request->port);
            break;
        case MIGHT_NET_RPC_LISTEN:
            request->result = net_socket_listen((int)request->owner_task_id,
                                                request->fd, request->backlog);
            break;
        case MIGHT_NET_RPC_ACCEPT:
            request->result = net_socket_accept((int)request->owner_task_id,
                                                request->fd, &request->address,
                                                &request->port);
            break;
        case MIGHT_NET_RPC_SEND:
            request->result = net_socket_send((int)request->owner_task_id,
                                              request->fd, request->data,
                                              request->length);
            break;
        case MIGHT_NET_RPC_RECV:
            request->result = net_socket_recv((int)request->owner_task_id,
                                              request->fd, request->data,
                                              request->length);
            if (request->result > 0) request->response_length = (uint32_t)request->result;
            break;
        case MIGHT_NET_RPC_SENDTO:
            request->result = net_socket_sendto((int)request->owner_task_id,
                                                request->fd, request->data,
                                                request->length, request->address,
                                                request->port);
            break;
        case MIGHT_NET_RPC_RECVFROM:
            request->result = net_socket_recvfrom((int)request->owner_task_id,
                                                  request->fd, request->data,
                                                  request->length, &request->address,
                                                  &request->port);
            if (request->result > 0) request->response_length = (uint32_t)request->result;
            break;
        case MIGHT_NET_RPC_CLOSE:
            request->result = net_socket_close((int)request->owner_task_id, request->fd);
            break;
        case MIGHT_NET_RPC_DNS_LOOKUP:
            if (!request->length || request->length > sizeof(request->data) ||
                request->data[request->length - 1] != '\0') {
                request->result = -1;
            } else {
                request->result = net_resolve_ipv4((const char *)request->data,
                                                   &request->address);
            }
            break;
        case MIGHT_NET_RPC_CLEANUP_OWNER:
            net_socket_close_task((int)request->owner_task_id);
            request->result = 0;
            break;
        default:
            request->result = -1;
            break;
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    if (net_stack_init() != 0) {
        might_print("[NETD] Unable to initialize userspace networking.\n");
        return 1;
    }

    might_print("[NETD] Userspace network service started.\n");
    for (;;) {
        struct might_net_rpc request = {0};
        net_stack_poll();
        net_socket_poll();

        int available = might_net_rpc_get(&request);
        if (available < 0) {
            might_print("[NETD] Request queue access failed.\n");
            might_sleep(100);
            continue;
        }
        if (available > 0) {
            dispatch_request(&request);
            if (might_net_rpc_complete(&request) < 0) {
                might_print("[NETD] Request completion failed.\n");
            }
        }
        might_sleep(1);
    }
}
