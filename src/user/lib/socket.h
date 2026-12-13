#ifndef MIGHT_SOCKET_H
#define MIGHT_SOCKET_H

#include "libmight.h"
#include "../../common_net.h"

typedef uint32_t socklen_t;

#define AF_INET       2
#define SOCK_STREAM   1
#define SOCK_DGRAM    2
#define IPPROTO_IP    0
#define IPPROTO_TCP   6
#define IPPROTO_UDP   17
#define INADDR_ANY    0U

struct hostent {
    char *h_name;
    char **h_aliases;
    int h_addrtype;
    int h_length;
    char **h_addr_list;
};

struct addrinfo {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
    socklen_t ai_addrlen;
    struct sockaddr *ai_addr;
    char *ai_canonname;
    struct addrinfo *ai_next;
};

#define EAI_FAIL    -1
#define EAI_NONAME  -2
#define EAI_AGAIN   -3
#define MIGHT_SOCKET_WOULD_BLOCK (-2)

/* Readiness-sensitive calls return MIGHT_SOCKET_WOULD_BLOCK instead of waiting. */
static inline uint16_t htons(uint16_t value) {
    return (uint16_t)((value << 8) | (value >> 8));
}

static inline uint16_t ntohs(uint16_t value) {
    return htons(value);
}

static inline uint32_t htonl(uint32_t value) {
    return ((value & 0x000000FFU) << 24) |
           ((value & 0x0000FF00U) << 8) |
           ((value & 0x00FF0000U) >> 8) |
           ((value & 0xFF000000U) >> 24);
}

static inline uint32_t ntohl(uint32_t value) {
    return htonl(value);
}

static inline int might_socket_call(uint64_t number, uint64_t a1, uint64_t a2,
                                    uint64_t a3, uint64_t a4, uint64_t a5) {
    return (int)might_syscall(number, a1, a2, a3, a4, a5);
}

static inline int socket(int domain, int type, int protocol) {
    return (int)might_syscall(SYS_SOCKET, domain, type, protocol, 0, 0);
}

static inline int connect(int fd, const struct sockaddr *address, socklen_t length) {
    return might_socket_call(SYS_CONNECT, fd, (uint64_t)address, length, 0, 0);
}

static inline int bind(int fd, const struct sockaddr *address, socklen_t length) {
    return (int)might_syscall(SYS_BIND, fd, (uint64_t)address, length, 0, 0);
}

static inline int listen(int fd, int backlog) {
    return (int)might_syscall(SYS_LISTEN, fd, backlog, 0, 0, 0);
}

static inline int accept(int fd, struct sockaddr *address, socklen_t *length) {
    return might_socket_call(SYS_ACCEPT, fd, (uint64_t)address,
                             (uint64_t)length, 0, 0);
}

static inline int send(int fd, const void *buffer, uint32_t length, int flags) {
    if (length > MIGHT_NET_RPC_DATA_CAPACITY) length = MIGHT_NET_RPC_DATA_CAPACITY;
    return might_socket_call(SYS_SEND, fd, (uint64_t)buffer, length, flags, 0);
}

static inline int recv(int fd, void *buffer, uint32_t length, int flags) {
    if (length > MIGHT_NET_RPC_DATA_CAPACITY) length = MIGHT_NET_RPC_DATA_CAPACITY;
    return might_socket_call(SYS_RECV, fd, (uint64_t)buffer, length, flags, 0);
}

static inline int sendto(int fd, const void *buffer, uint32_t length, int flags,
                         const struct sockaddr *address, socklen_t address_length) {
    if (flags) return -1;
    if (!address) return send(fd, buffer, length, flags);
    if (length > MIGHT_NET_RPC_DATA_CAPACITY) return -1;
    return might_socket_call(SYS_SENDTO, fd, (uint64_t)buffer, length,
                             (uint64_t)address, address_length);
}

static inline int recvfrom(int fd, void *buffer, uint32_t length, int flags,
                           struct sockaddr *address, socklen_t *address_length) {
    if (flags) return -1;
    if (length > MIGHT_NET_RPC_DATA_CAPACITY) length = MIGHT_NET_RPC_DATA_CAPACITY;
    return might_socket_call(SYS_RECVFROM, fd, (uint64_t)buffer, length,
                             (uint64_t)address, (uint64_t)address_length);
}

static inline int close(int fd) {
    return (int)might_syscall(SYS_CLOSE, fd, 0, 0, 0, 0);
}

static inline int inet_aton(const char *text, struct in_addr *address) {
    if (!text || !address) return 0;
    uint32_t value = 0;
    unsigned int octets = 0;
    unsigned int digit_count = 0;
    unsigned int octet = 0;
    for (unsigned int i = 0; ; i++) {
        char ch = text[i];
        if (ch >= '0' && ch <= '9') {
            octet = octet * 10U + (unsigned int)(ch - '0');
            if (octet > 255U || ++digit_count > 3U) return 0;
        } else if (ch == '.' || ch == '\0') {
            if (!digit_count || octets >= 4U) return 0;
            value = (value << 8) | octet;
            octets++;
            digit_count = 0;
            octet = 0;
            if (ch == '\0') break;
        } else {
            return 0;
        }
    }
    if (octets != 4U) return 0;
    address->s_addr = htonl(value);
    return 1;
}

static inline int inet_pton(int family, const char *text, void *address) {
    return family == AF_INET ? inet_aton(text, (struct in_addr *)address) : 0;
}

static inline int might_resolve_ipv4(const char *hostname, struct in_addr *address) {
    if (!hostname || !address) return -1;
    if (inet_aton(hostname, address)) return 0;
    return might_socket_call(SYS_DNS_LOOKUP, (uint64_t)hostname,
                             (uint64_t)&address->s_addr, 0, 0, 0);
}

static inline struct hostent *gethostbyname(const char *hostname) {
    static struct hostent result;
    static char *aliases[1];
    static char *addresses[2];
    static struct in_addr address;
    if (might_resolve_ipv4(hostname, &address) != 0) return (struct hostent *)0;
    result.h_name = (char *)hostname;
    result.h_aliases = aliases;
    result.h_addrtype = AF_INET;
    result.h_length = sizeof(address.s_addr);
    addresses[0] = (char *)&address;
    addresses[1] = (char *)0;
    result.h_addr_list = addresses;
    return &result;
}

static inline int getaddrinfo(const char *node, const char *service,
                              const struct addrinfo *hints, struct addrinfo **result) {
    static struct addrinfo info;
    static struct sockaddr_in address;
    uint32_t port = 0;
    if (!node || !result) return EAI_NONAME;
    if (hints && hints->ai_family && hints->ai_family != AF_INET) return EAI_NONAME;
    if (service) {
        for (unsigned int i = 0; service[i]; i++) {
            if (service[i] < '0' || service[i] > '9') return EAI_NONAME;
            port = port * 10U + (unsigned int)(service[i] - '0');
            if (port > 65535U) return EAI_NONAME;
        }
    }
    int resolve_result = might_resolve_ipv4(node, &address.sin_addr);
    if (resolve_result == MIGHT_SOCKET_WOULD_BLOCK) return EAI_AGAIN;
    if (resolve_result != 0) return EAI_NONAME;
    address.sin_family = AF_INET;
    address.sin_port = htons((uint16_t)port);
    for (unsigned int i = 0; i < sizeof(address.sin_zero); i++) address.sin_zero[i] = 0;
    info.ai_flags = hints ? hints->ai_flags : 0;
    info.ai_family = AF_INET;
    info.ai_socktype = hints ? hints->ai_socktype : 0;
    info.ai_protocol = hints ? hints->ai_protocol : 0;
    info.ai_addrlen = sizeof(address);
    info.ai_addr = (struct sockaddr *)&address;
    info.ai_canonname = (char *)0;
    info.ai_next = (struct addrinfo *)0;
    *result = &info;
    return 0;
}

static inline void freeaddrinfo(struct addrinfo *result) {
    (void)result;
}

#endif
