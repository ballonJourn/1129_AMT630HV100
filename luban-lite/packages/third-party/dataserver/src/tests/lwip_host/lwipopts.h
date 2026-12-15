/* lwIP for the host tests of the modules taken over from esp32_nat_router: the core of lwIP 2.1.2 of the SDK,
 * without an operating system, with Ethernet, ARP and UDP; checksums of what comes in are not checked because the
 * tests build their frames by hand. */
#ifndef LWIPOPTS_H
#define LWIPOPTS_H

#define NO_SYS 1
#define LWIP_TIMERS 1
#define SYS_LIGHTWEIGHT_PROT 0
#define LWIP_SOCKET 0
#define LWIP_NETCONN 0
#define LWIP_NETIF_API 0
#define LWIP_IPV4 1
#define LWIP_IPV6 0
#define LWIP_ARP 1
#define ETHARP_SUPPORT_STATIC_ENTRIES 1 /* the tests make up the neighbours of the hotspot interface */
#define LWIP_ETHERNET 1
#define LWIP_ICMP 1
#define LWIP_UDP 1
#define LWIP_TCP 0
#define LWIP_DHCP 0
#define LWIP_AUTOIP 0
#define LWIP_IGMP 0
#define LWIP_DNS 0
#define LWIP_RAW 1
#define LWIP_STATS 0
#define CHECKSUM_CHECK_IP 0
#define CHECKSUM_CHECK_UDP 0
#define MEM_ALIGNMENT 8
#define MEM_SIZE (64 * 1024)
#define MEMP_NUM_PBUF 32
#define MEMP_NUM_UDP_PCB 8
#define MEMP_NUM_SYS_TIMEOUT 16
#define PBUF_POOL_SIZE 32
#define PBUF_POOL_BUFSIZE 1600
#define ETH_PAD_SIZE 0
/* as in the lwipopts.h of the board (when LWIP_USING_DHCPD is on): requests for port 67 are let in with the address
 * 0.0.0.0 as their source; without this a DHCP server hears nothing */
#define LWIP_IP_ACCEPT_UDP_PORT(port) ((port) == PP_NTOHS(67))


/* -DLWIP_HOST_TRACE: lwIP says what it does with a frame (for looking for a fault, not for the tests) */
#ifdef LWIP_HOST_TRACE
#define LWIP_DEBUG 1
#define LWIP_DBG_MIN_LEVEL LWIP_DBG_LEVEL_ALL
#define LWIP_DBG_TYPES_ON LWIP_DBG_ON
#define IP_DEBUG LWIP_DBG_ON
#define UDP_DEBUG LWIP_DBG_ON
#define ETHARP_DEBUG LWIP_DBG_ON
#define NETIF_DEBUG LWIP_DBG_ON
#endif

#endif
