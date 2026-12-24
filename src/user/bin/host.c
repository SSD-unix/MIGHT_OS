#include "../lib/libmight.h"
#include "../lib/socket.h"

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1] || !argv[1][0]) {
        might_print("Usage: host <hostname>\n");
        return 1;
    }

    struct addrinfo hints;
    for (size_t i = 0; i < sizeof(hints); i++) ((unsigned char*)&hints)[i] = 0;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo* res = 0;
    if (getaddrinfo(argv[1], 0, &hints, &res) != 0 || !res || !res->ai_addr) {
        might_print("host: could not resolve ");
        might_print(argv[1]);
        might_print("\n");
        return 1;
    }

    struct sockaddr_in* sin = (struct sockaddr_in*)res->ai_addr;
    uint32_t ip = sin->sin_addr.s_addr;
    might_print(argv[1]);
    might_print(" has address ");
    might_print_int((int)(ip & 0xFF));
    might_print(".");
    might_print_int((int)((ip >> 8) & 0xFF));
    might_print(".");
    might_print_int((int)((ip >> 16) & 0xFF));
    might_print(".");
    might_print_int((int)((ip >> 24) & 0xFF));
    might_print("\n");

    freeaddrinfo(res);
    return 0;
}
