#ifndef MIGHT_LWIPOPTS_H
#define MIGHT_LWIPOPTS_H

#define NO_SYS                         1
#define LWIP_SOCKET                    0
#define LWIP_NETCONN                   0
#define LWIP_NETIF_API                 0

#define LWIP_IPV4                      1
#define LWIP_IPV6                      0
#define LWIP_ETHERNET                  1
#define LWIP_ARP                       1
#define LWIP_ICMP                      1
#define LWIP_UDP                       1
#define LWIP_TCP                       1
#define LWIP_DHCP                      1
#define LWIP_DHCP_MAX_DNS_SERVERS      2
#define LWIP_DNS                       1
#define LWIP_IGMP                      0
#define LWIP_AUTOIP                    0
#define LWIP_ACD                       0
#define LWIP_DHCP_DOES_ACD_CHECK       0

#define LWIP_NETIF_HOSTNAME            1
#define LWIP_SINGLE_NETIF              1
#define LWIP_NETIF_LINK_CALLBACK       1
#define LWIP_NETIF_STATUS_CALLBACK     1

#define MEM_ALIGNMENT                  8
#define MEM_SIZE                       32768
#define MEMP_NUM_PBUF                  24
#define MEMP_NUM_RAW_PCB               2
#define MEMP_NUM_UDP_PCB               12
#define MEMP_NUM_TCP_PCB               12
#define MEMP_NUM_TCP_PCB_LISTEN        8
#define MEMP_NUM_TCP_SEG               48
#define MEMP_NUM_SYS_TIMEOUT           12
#define MEMP_NUM_ARP_QUEUE             4
#define PBUF_POOL_SIZE                 20
#define PBUF_POOL_BUFSIZE              1600
#define ARP_TABLE_SIZE                 10
#define ARP_QUEUEING                   1

#define TCP_MSS                        1460
#define TCP_WND                        (4 * TCP_MSS)
#define TCP_SND_BUF                    (4 * TCP_MSS)
#define TCP_SND_QUEUELEN               (4 * TCP_SND_BUF / TCP_MSS)
#define TCP_QUEUE_OOSEQ                0

#define IP_REASSEMBLY                  1
#define IP_FRAG                        1
#define LWIP_STATS                     0
#define MIB2_STATS                     0
#define LWIP_DEBUG                     0
#define LWIP_TIMERS                    1
#define LWIP_TIMERS_CUSTOM             0
#define SYS_LIGHTWEIGHT_PROT           0

#endif
