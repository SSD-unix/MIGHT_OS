#include "socket_kernel.h"

#include "../common.h"
#include "lwip/def.h"
#include "lwip/dns.h"
#include "lwip/err.h"
#include "lwip/ip_addr.h"
#include "lwip/pbuf.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "net_stack.h"

#define SOCKET_COUNT 16
#define TCP_RX_CAPACITY 8192
#define UDP_QUEUE_DEPTH 4
#define UDP_PAYLOAD_CAPACITY 1472
#define ACCEPT_QUEUE_DEPTH 8
#define DNS_PENDING_COUNT 8
#define SOCKET_WOULD_BLOCK (-2)
#define CONNECT_TIMEOUT_TICKS (30U * 30U)
#define NETWORK_CONFIG_TIMEOUT_TICKS (15U * 30U)

enum socket_kind {
    SOCKET_STREAM = 1,
    SOCKET_DATAGRAM = 2
};

enum socket_state {
    SOCKET_OPEN,
    SOCKET_CONNECTING,
    SOCKET_CONNECTED,
    SOCKET_LISTENING,
    SOCKET_FAILED
};

struct udp_packet {
    uint16_t length;
    uint32_t address;
    uint16_t port;
    uint8_t bytes[UDP_PAYLOAD_CAPACITY];
};

struct socket_entry {
    uint32_t generation;
    int owner;
    uint8_t used;
    uint8_t kind;
    uint8_t state;
    uint8_t bound;
    uint8_t peer_closed;
    uint8_t connect_timing;
    uint16_t rx_head;
    uint16_t rx_count;
    uint8_t accept_head;
    uint8_t accept_count;
    uint8_t udp_head;
    uint8_t udp_count;
    int error;
    uint32_t connect_started_ticks;
    struct tcp_pcb *tcp;
    struct udp_pcb *udp;
    uint8_t tcp_rx[TCP_RX_CAPACITY];
    int accepted[ACCEPT_QUEUE_DEPTH];
    struct udp_packet udp_packets[UDP_QUEUE_DEPTH];
};

static struct socket_entry sockets[SOCKET_COUNT];
static uint8_t socket_stack_ready;

static err_t tcp_receive(void *argument, struct tcp_pcb *pcb,
                         struct pbuf *packet, err_t error);
static void tcp_error(void *argument, err_t error);

struct dns_wait {
    uint8_t used;
    uint8_t completed;
    uint8_t succeeded;
    char hostname[256];
    ip_addr_t address;
};

static struct dns_wait dns_waits[DNS_PENDING_COUNT];

static int configuration_ready(void) {
    return net_stack_is_configured();
}

static struct socket_entry *socket_from_fd(int owner, int fd) {
    if (fd <= 0) return NULL;
    unsigned int slot = (unsigned int)fd & 0x1FU;
    uint32_t generation = (uint32_t)fd >> 5;
    if (slot >= SOCKET_COUNT || !generation) return NULL;
    struct socket_entry *entry = &sockets[slot];
    if (!entry->used || entry->generation != generation || entry->owner != owner) return NULL;
    return entry;
}

static int socket_fd(const struct socket_entry *entry) {
    unsigned int slot = (unsigned int)(entry - sockets);
    return (int)((entry->generation << 5) | slot);
}

static struct socket_entry *allocate_socket(int owner, int kind) {
    for (unsigned int i = 0; i < SOCKET_COUNT; i++) {
        struct socket_entry *entry = &sockets[i];
        if (entry->used) continue;
        uint32_t generation = entry->generation;
        if (!generation) generation = 1;
        memset(entry, 0, sizeof(*entry));
        entry->generation = generation;
        entry->owner = owner;
        entry->kind = (uint8_t)kind;
        entry->state = SOCKET_OPEN;
        entry->used = 1;
        return entry;
    }
    return NULL;
}

static void release_socket(struct socket_entry *entry) {
    uint32_t generation = (entry->generation + 1U) & 0x03FFFFFFU;
    if (!generation) generation = 1;
    memset(entry, 0, sizeof(*entry));
    entry->generation = generation;
}

static void tcp_set_callbacks(struct socket_entry *entry, struct tcp_pcb *pcb) {
    tcp_arg(pcb, entry);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_recv(pcb, tcp_receive);
    tcp_err(pcb, tcp_error);
}

static err_t tcp_receive(void *argument, struct tcp_pcb *pcb, struct pbuf *packet, err_t error) {
    struct socket_entry *entry = argument;
    if (!entry || !entry->used) {
        if (packet) pbuf_free(packet);
        return ERR_OK;
    }
    if (error != ERR_OK) {
        if (packet) pbuf_free(packet);
        entry->state = SOCKET_FAILED;
        entry->error = error;
        return ERR_OK;
    }
    if (!packet) {
        entry->peer_closed = 1;
        return ERR_OK;
    }
    uint16_t bytes = packet->tot_len;
    if (bytes > TCP_RX_CAPACITY - entry->rx_count) return ERR_MEM;

    uint32_t tail = (entry->rx_head + entry->rx_count) % TCP_RX_CAPACITY;
    uint16_t first = (uint16_t)(TCP_RX_CAPACITY - tail);
    if (first > bytes) first = bytes;
    if (pbuf_copy_partial(packet, entry->tcp_rx + tail, first, 0) != first) {
        return ERR_MEM;
    }
    if (bytes > first &&
        pbuf_copy_partial(packet, entry->tcp_rx, (uint16_t)(bytes - first), first) != bytes - first) {
        return ERR_MEM;
    }
    entry->rx_count += bytes;
    tcp_recved(pcb, bytes);
    pbuf_free(packet);
    return ERR_OK;
}

static void tcp_error(void *argument, err_t error) {
    struct socket_entry *entry = argument;
    if (!entry || !entry->used) return;
    entry->tcp = NULL;
    entry->state = SOCKET_FAILED;
    entry->error = error;
    entry->connect_timing = 0;
}

static err_t tcp_connected(void *argument, struct tcp_pcb *pcb, err_t error) {
    struct socket_entry *entry = argument;
    if (!entry || !entry->used) return ERR_ABRT;
    if (error == ERR_OK) {
        entry->tcp = pcb;
        entry->state = SOCKET_CONNECTED;
        entry->connect_timing = 0;
        return ERR_OK;
    }
    entry->state = SOCKET_FAILED;
    entry->error = error;
    entry->connect_timing = 0;
    return ERR_OK;
}

static err_t tcp_accept_callback(void *argument, struct tcp_pcb *pcb, err_t error) {
    struct socket_entry *listener = argument;
    if (!listener || !listener->used || listener->state != SOCKET_LISTENING) return ERR_ABRT;
    if (error != ERR_OK) return error;
    if (listener->accept_count == ACCEPT_QUEUE_DEPTH) return ERR_MEM;

    struct socket_entry *child = allocate_socket(listener->owner, SOCKET_STREAM);
    if (!child) return ERR_MEM;
    child->tcp = pcb;
    child->state = SOCKET_CONNECTED;
    tcp_set_callbacks(child, pcb);
    unsigned int tail = (listener->accept_head + listener->accept_count) % ACCEPT_QUEUE_DEPTH;
    listener->accepted[tail] = socket_fd(child);
    listener->accept_count++;
    tcp_backlog_accepted(pcb);
    return ERR_OK;
}

static void udp_receive(void *argument, struct udp_pcb *pcb, struct pbuf *packet,
                        const ip_addr_t *address, u16_t port) {
    struct socket_entry *entry = argument;
    LWIP_UNUSED_ARG(pcb);
    if (!packet) return;
    if (!entry || !entry->used || entry->udp_count == UDP_QUEUE_DEPTH) {
        pbuf_free(packet);
        return;
    }

    unsigned int tail = (entry->udp_head + entry->udp_count) % UDP_QUEUE_DEPTH;
    struct udp_packet *queued = &entry->udp_packets[tail];
    uint16_t length = packet->tot_len;
    if (length > UDP_PAYLOAD_CAPACITY) length = UDP_PAYLOAD_CAPACITY;
    queued->length = length;
    queued->address = address->addr;
    queued->port = port;
    if (pbuf_copy_partial(packet, queued->bytes, length, 0) != length) {
        pbuf_free(packet);
        return;
    }
    entry->udp_count++;
    pbuf_free(packet);
}

static void dns_complete(const char *name, const ip_addr_t *address, void *argument) {
    struct dns_wait *wait = argument;
    LWIP_UNUSED_ARG(name);
    if (!wait) return;
    if (address) {
        ip_addr_copy(wait->address, *address);
        wait->succeeded = 1;
    }
    wait->completed = 1;
}

static int dns_name_equal(const char *left, const char *right) {
    while (*left && *right && *left == *right) {
        left++;
        right++;
    }
    return *left == *right;
}

static struct pbuf *make_udp_packet(const void *buffer, uint32_t length) {
    if (length > UDP_PAYLOAD_CAPACITY || length > UINT16_MAX) return NULL;
    struct pbuf *packet = pbuf_alloc(PBUF_TRANSPORT, (u16_t)length, PBUF_RAM);
    if (!packet) return NULL;
    if (length && pbuf_take(packet, buffer, (u16_t)length) != ERR_OK) {
        pbuf_free(packet);
        return NULL;
    }
    return packet;
}

int net_socket_create(int owner, int domain, int type, int protocol) {
    if (!socket_stack_ready || domain != 2 ||
        (protocol && protocol != (type == SOCKET_STREAM ? 6 : 17))) return -1;
    if (type != 1 && type != 2) return -1;

    struct socket_entry *entry = allocate_socket(owner, type);
    if (!entry) return -1;
    if (type == SOCKET_STREAM) {
        entry->tcp = tcp_new();
        if (!entry->tcp) {
            release_socket(entry);
            return -1;
        }
    } else {
        entry->udp = udp_new();
        if (!entry->udp) {
            release_socket(entry);
            return -1;
        }
        udp_recv(entry->udp, udp_receive, entry);
    }
    return socket_fd(entry);
}

int net_socket_bind(int owner, int fd, uint32_t address, uint16_t port) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry || entry->state != SOCKET_OPEN || entry->bound) return -1;
    ip_addr_t local;
    ip_addr_set_zero(&local);
    local.addr = address;
    err_t result = entry->kind == SOCKET_STREAM ?
        tcp_bind(entry->tcp, &local, port) : udp_bind(entry->udp, &local, port);
    if (result != ERR_OK) return -1;
    entry->bound = 1;
    return 0;
}

int net_socket_listen(int owner, int fd, int backlog) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry || entry->kind != SOCKET_STREAM || entry->state != SOCKET_OPEN) return -1;
    if (backlog < 1) backlog = 1;
    if (backlog > ACCEPT_QUEUE_DEPTH) backlog = ACCEPT_QUEUE_DEPTH;
    err_t error;
    struct tcp_pcb *listener = tcp_listen_with_backlog_and_err(entry->tcp, (u8_t)backlog, &error);
    if (!listener) return -1;
    entry->tcp = listener;
    entry->state = SOCKET_LISTENING;
    tcp_arg(listener, entry);
    tcp_accept(listener, tcp_accept_callback);
    return 0;
}

int net_socket_accept(int owner, int fd, uint32_t *address, uint16_t *port) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry || entry->state != SOCKET_LISTENING) return -1;
    if (!entry->accept_count) return SOCKET_WOULD_BLOCK;

    int child_fd = entry->accepted[entry->accept_head];
    entry->accept_head = (entry->accept_head + 1) % ACCEPT_QUEUE_DEPTH;
    entry->accept_count--;
    struct socket_entry *child = socket_from_fd(owner, child_fd);
    if (!child || !child->tcp) return -1;
    if (address || port) {
        ip_addr_t peer;
        u16_t peer_port;
        if (tcp_tcp_get_tcp_addrinfo(child->tcp, 0, &peer, &peer_port) != ERR_OK) return -1;
        if (address) *address = peer.addr;
        if (port) *port = peer_port;
    }
    return child_fd;
}

int net_socket_connect(int owner, int fd, uint32_t address, uint16_t port) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry) return -1;
    if (entry->state == SOCKET_CONNECTED) return 0;
    if (entry->state == SOCKET_CONNECTING) {
        if ((uint32_t)(net_stack_ticks() - entry->connect_started_ticks) <
            CONNECT_TIMEOUT_TICKS) return SOCKET_WOULD_BLOCK;
        if (entry->tcp) {
            tcp_arg(entry->tcp, NULL);
            tcp_err(entry->tcp, NULL);
            tcp_abort(entry->tcp);
            entry->tcp = NULL;
        }
        entry->state = SOCKET_FAILED;
        entry->connect_timing = 0;
        return -1;
    }
    if (entry->state != SOCKET_OPEN) return -1;
    if (!configuration_ready()) {
        uint32_t now = net_stack_ticks();
        if (!entry->connect_timing) {
            entry->connect_timing = 1;
            entry->connect_started_ticks = now;
        }
        if ((uint32_t)(now - entry->connect_started_ticks) >=
            NETWORK_CONFIG_TIMEOUT_TICKS) {
            entry->state = SOCKET_FAILED;
            entry->connect_timing = 0;
            return -1;
        }
        return SOCKET_WOULD_BLOCK;
    }
    entry->connect_timing = 0;
    ip_addr_t remote;
    ip_addr_set_zero(&remote);
    remote.addr = address;

    if (entry->kind == SOCKET_DATAGRAM) {
        if (udp_connect(entry->udp, &remote, port) != ERR_OK) return -1;
        entry->state = SOCKET_CONNECTED;
        return 0;
    }

    entry->state = SOCKET_CONNECTING;
    entry->connect_started_ticks = net_stack_ticks();
    entry->connect_timing = 1;
    if (tcp_connect(entry->tcp, &remote, port, tcp_connected) != ERR_OK) {
        entry->state = SOCKET_OPEN;
        return -1;
    }
    tcp_arg(entry->tcp, entry);
    tcp_recv(entry->tcp, tcp_receive);
    tcp_err(entry->tcp, tcp_error);
    return SOCKET_WOULD_BLOCK;
}

int net_socket_send(int owner, int fd, const void *buffer, uint32_t length) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry || (!buffer && length)) return -1;
    if (!length) return 0;

    if (entry->kind == SOCKET_DATAGRAM) {
        if (entry->state != SOCKET_CONNECTED) return -1;
        struct pbuf *packet = make_udp_packet(buffer, length);
        if (!packet) return -1;
        err_t error = udp_send(entry->udp, packet);
        pbuf_free(packet);
        return error == ERR_OK ? (int)length : -1;
    }

    if (entry->state == SOCKET_CONNECTING) return SOCKET_WOULD_BLOCK;
    if (entry->state != SOCKET_CONNECTED || !entry->tcp) return -1;
    u16_t available = tcp_sndbuf(entry->tcp);
    if (!available) return SOCKET_WOULD_BLOCK;
    uint32_t chunk = length < available ? length : available;
    if (chunk > UINT16_MAX) chunk = UINT16_MAX;
    err_t error = tcp_write(entry->tcp, buffer, (u16_t)chunk, TCP_WRITE_FLAG_COPY);
    if (error == ERR_MEM) return SOCKET_WOULD_BLOCK;
    if (error != ERR_OK) return -1;
    return tcp_output(entry->tcp) == ERR_OK ? (int)chunk : -1;
}

int net_socket_recv(int owner, int fd, void *buffer, uint32_t length) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry || (!buffer && length)) return -1;
    if (!length) return 0;

    if (entry->kind == SOCKET_DATAGRAM) {
        return net_socket_recvfrom(owner, fd, buffer, length, NULL, NULL);
    }
    if (entry->state != SOCKET_CONNECTED && entry->state != SOCKET_FAILED &&
        entry->state != SOCKET_CONNECTING) return -1;
    if (!entry->rx_count) {
        if (entry->peer_closed) return 0;
        if (entry->state == SOCKET_FAILED) return -1;
        return SOCKET_WOULD_BLOCK;
    }

    uint32_t copied = length < entry->rx_count ? length : entry->rx_count;
    uint32_t first = TCP_RX_CAPACITY - entry->rx_head;
    if (first > copied) first = copied;
    if (first) memcpy(buffer, entry->tcp_rx + entry->rx_head, first);
    if (copied > first) memcpy((uint8_t *)buffer + first, entry->tcp_rx, copied - first);
    entry->rx_head = (entry->rx_head + copied) % TCP_RX_CAPACITY;
    entry->rx_count -= copied;
    return (int)copied;
}

int net_socket_sendto(int owner, int fd, const void *buffer, uint32_t length,
                      uint32_t address, uint16_t port) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry || entry->kind != SOCKET_DATAGRAM || (!buffer && length)) return -1;
    if (!configuration_ready()) return SOCKET_WOULD_BLOCK;
    ip_addr_t remote;
    ip_addr_set_zero(&remote);
    remote.addr = address;
    struct pbuf *packet = make_udp_packet(buffer, length);
    if (!packet) return -1;
    err_t error = udp_sendto(entry->udp, packet, &remote, port);
    pbuf_free(packet);
    return error == ERR_OK ? (int)length : -1;
}

int net_socket_recvfrom(int owner, int fd, void *buffer, uint32_t length,
                        uint32_t *address, uint16_t *port) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry || entry->kind != SOCKET_DATAGRAM || (!buffer && length)) return -1;
    if (!entry->udp_count) return SOCKET_WOULD_BLOCK;
    struct udp_packet *packet = &entry->udp_packets[entry->udp_head];
    uint32_t copied = length < packet->length ? length : packet->length;
    if (copied) memcpy(buffer, packet->bytes, copied);
    if (address) *address = packet->address;
    if (port) *port = packet->port;
    entry->udp_head = (entry->udp_head + 1) % UDP_QUEUE_DEPTH;
    entry->udp_count--;
    return (int)copied;
}

int net_socket_close(int owner, int fd) {
    struct socket_entry *entry = socket_from_fd(owner, fd);
    if (!entry) return -1;
    if (entry->tcp) {
        struct tcp_pcb *pcb = entry->tcp;
        tcp_arg(entry->tcp, NULL);
        tcp_recv(entry->tcp, NULL);
        tcp_sent(entry->tcp, NULL);
        tcp_err(entry->tcp, NULL);
        if (tcp_close(pcb) != ERR_OK) {
            tcp_arg(pcb, entry);
            if (entry->state == SOCKET_LISTENING) {
                tcp_accept(pcb, tcp_accept_callback);
            } else {
                tcp_recv(pcb, tcp_receive);
                tcp_err(pcb, tcp_error);
            }
            return -1;
        }
        entry->tcp = NULL;
    }
    if (entry->udp) udp_remove(entry->udp);
    release_socket(entry);
    return 0;
}

int net_resolve_ipv4(const char *hostname, uint32_t *address) {
    if (!socket_stack_ready || !hostname || !address || !hostname[0]) return -1;
    if (!configuration_ready()) return SOCKET_WOULD_BLOCK;

    struct dns_wait *wait = NULL;
    for (unsigned int i = 0; i < DNS_PENDING_COUNT; i++) {
        if (dns_waits[i].used && dns_name_equal(dns_waits[i].hostname, hostname)) {
            wait = &dns_waits[i];
            break;
        }
    }
    if (wait) {
        if (!wait->completed) return SOCKET_WOULD_BLOCK;
        int succeeded = wait->succeeded;
        if (succeeded) *address = wait->address.addr;
        wait->used = 0;
        return succeeded ? 0 : -1;
    }

    for (unsigned int i = 0; i < DNS_PENDING_COUNT; i++) {
        if (!dns_waits[i].used) {
            wait = &dns_waits[i];
            break;
        }
    }
    if (!wait) return SOCKET_WOULD_BLOCK;
    memset(wait, 0, sizeof(*wait));
    wait->used = 1;
    unsigned int name_length = 0;
    while (name_length < sizeof(wait->hostname) - 1 && hostname[name_length]) {
        wait->hostname[name_length] = hostname[name_length];
        name_length++;
    }
    if (hostname[name_length]) {
        wait->used = 0;
        return -1;
    }

    ip_addr_t result;
    err_t error = dns_gethostbyname(wait->hostname, &result, dns_complete, wait);
    if (error == ERR_OK) {
        *address = result.addr;
        wait->used = 0;
        return 0;
    }
    if (error != ERR_INPROGRESS) {
        wait->used = 0;
        return -1;
    }
    return SOCKET_WOULD_BLOCK;
}

void net_socket_poll(void) {
    uint32_t now = net_stack_ticks();
    for (unsigned int i = 0; i < SOCKET_COUNT; i++) {
        struct socket_entry *entry = &sockets[i];
        if (!entry->used || entry->state != SOCKET_CONNECTING ||
            (uint32_t)(now - entry->connect_started_ticks) < CONNECT_TIMEOUT_TICKS) {
            continue;
        }
        if (entry->tcp) {
            tcp_arg(entry->tcp, NULL);
            tcp_err(entry->tcp, NULL);
            tcp_abort(entry->tcp);
            entry->tcp = NULL;
        }
        entry->state = SOCKET_FAILED;
        entry->error = -1;
        entry->connect_timing = 0;
    }
}

void net_socket_close_task(int task_id) {
    for (unsigned int i = 0; i < SOCKET_COUNT; i++) {
        struct socket_entry *entry = &sockets[i];
        if (!entry->used || entry->owner != task_id) continue;
        if (entry->tcp) {
            tcp_arg(entry->tcp, NULL);
            tcp_err(entry->tcp, NULL);
            tcp_abort(entry->tcp);
        }
        if (entry->udp) udp_remove(entry->udp);
        release_socket(entry);
    }
}

void net_socket_stack_ready(void) {
    socket_stack_ready = 1;
}
