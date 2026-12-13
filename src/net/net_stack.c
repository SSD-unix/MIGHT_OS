#include "net_stack.h"

#include "../user/lib/libmight.h"
#include "../user/lib/net_service.h"

#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/sys.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"

static struct netif ethernet_netif;
static uint8_t stack_ready;
static uint8_t network_configured;
static uint32_t random_state = 0x6D2B79F5U;
extern void net_socket_stack_ready(void);

u32_t sys_now(void) {
    return (u32_t)(((uint64_t)might_get_ticks() * 1000U) / 30U);
}

uint32_t net_stack_ticks(void) {
    return might_get_ticks();
}

int net_stack_is_configured(void) {
    return network_configured;
}

u32_t lwip_port_random(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    random_state += sys_now();
    return random_state;
}

void lwip_port_assert(const char *message, const char *file, int line) {
    (void)message;
    (void)file;
    (void)line;
    might_print("[lwIP] fatal assertion; stopping network service.\n");
    might_exit(1);
}

static err_t e1000_link_output(struct netif *netif, struct pbuf *packet) {
    uint8_t frame[2048];
    LWIP_UNUSED_ARG(netif);
    if (!packet || packet->tot_len > sizeof(frame)) return ERR_BUF;
    if (pbuf_copy_partial(packet, frame, packet->tot_len, 0) != packet->tot_len) {
        return ERR_BUF;
    }
    return might_net_send_frame(frame, packet->tot_len) == 0 ? ERR_OK : ERR_IF;
}

static err_t e1000_netif_init(struct netif *netif) {
    uint8_t mac[6];
    if (might_net_get_mac(mac) != 0) return ERR_IF;
    netif->name[0] = 'e';
    netif->name[1] = '0';
    netif->output = etharp_output;
    netif->linkoutput = e1000_link_output;
    netif->mtu = 1500;
    netif->hwaddr_len = sizeof(mac);
    for (unsigned int i = 0; i < sizeof(mac); i++) netif->hwaddr[i] = mac[i];
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;
    return ERR_OK;
}

static void network_status_changed(struct netif *netif) {
    if (ip4_addr_isany_val(*netif_ip4_addr(netif))) return;
    network_configured = 1;
    might_print("[NET] DHCP IPv4 lease acquired.\n");
    const ip_addr_t *dns_server = dns_getserver(0);
    if (dns_server && dns_server->addr) {
        might_print("[NET] DHCP DNS server configured.\n");
    }
}

int net_stack_init(void) {
    uint8_t mac[6];
    if (might_net_get_mac(mac) != 0) {
        might_print("[NET] No supported e1000 device; network stack disabled.\n");
        return -1;
    }

    lwip_init();

    ip4_addr_t address, netmask, gateway;
    IP4_ADDR(&address, 0, 0, 0, 0);
    IP4_ADDR(&netmask, 0, 0, 0, 0);
    IP4_ADDR(&gateway, 0, 0, 0, 0);
    if (!netif_add(&ethernet_netif, &address, &netmask, &gateway, NULL,
                   e1000_netif_init, ethernet_input)) {
        might_print("[NET] Failed to register e1000 network interface.\n");
        return -1;
    }

    netif_set_default(&ethernet_netif);
    netif_set_status_callback(&ethernet_netif, network_status_changed);
    netif_set_up(&ethernet_netif);
    netif_set_link_up(&ethernet_netif);
    netif_set_hostname(&ethernet_netif, "might-os");

    if (dhcp_start(&ethernet_netif) != ERR_OK) {
        netif_remove(&ethernet_netif);
        might_print("[NET] DHCP client could not be started.\n");
        return -1;
    }

    stack_ready = 1;
    net_socket_stack_ready();
    might_print("[NET] Userspace lwIP IPv4, TCP and UDP ready; DHCP negotiation started.\n");
    return 0;
}

void net_stack_poll(void) {
    uint8_t frame[2048];
    int received;

    if (!stack_ready) return;

    while ((received = might_net_receive_frame(frame, sizeof(frame))) > 0) {
        uint16_t length = (uint16_t)received;
        if (length < 14 || length > sizeof(frame)) continue;
        struct pbuf *packet = pbuf_alloc(PBUF_RAW, length, PBUF_POOL);
        if (!packet) continue;
        if (pbuf_take(packet, frame, length) != ERR_OK) {
            pbuf_free(packet);
            continue;
        }
        ethernet_netif.input(packet, &ethernet_netif);
    }

    sys_check_timeouts();
}
