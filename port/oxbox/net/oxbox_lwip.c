/*
OXBOX_LWIP.C

The online branch's own network stack (online test build 2, OXBOX_NET_LWIP only): lwIP (port/third_party/lwip) on the
Xbox's network card (nxdk's driver, port/third_party/nxdk_net), in place of Halo's XNet, which has no IP address and
can't reach the internet (online test build 1). XNet and lwIP can't share the card, so this build doesn't start XNet:
Halo's Winsock and XNet calls are answered on lwIP (oxbox_lwip_ws.c), system link and internet play included.

oxbox_lwip_start, from transport_initialize: the stack's thread, the card, DHCP (a link-local 169.254.x.y address
when no DHCP server answers). (v1.283: the online test that then tried DNS, STUN, a broker and a PC from its own
thread is gone; the stack's statistics are logged with oxbox_net.c's 10-second report.)
*/

#include "lwip/opt.h"
#include "lwip/autoip.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/inet.h"
#include "lwip/netdb.h"
#include "lwip/netif.h"
#include "lwip/prot/dhcp.h"
#include "lwip/sockets.h"
#include "lwip/tcpip.h"
#include "netif/ethernet.h"

#include <stdarg.h>

#include "oxbox_kernel.h"

#if defined(OXBOX_NET_LWIP)

err_t nvnetif_init(struct netif *netif);   /* nvnetdrv_lwip.c */

int halo_linux_snprintf(char *buffer, size_t count, const char *format, ...);

static struct netif xbox_netif;
static volatile int stack_state;   /* 0 not started, 1 starting, 2 up, -1 failed */

static void status_callback(struct netif *netif)
{
	char address[16], mask[16], gateway[16];

	ip4addr_ntoa_r(netif_ip4_addr(netif), address, sizeof(address));
	ip4addr_ntoa_r(netif_ip4_netmask(netif), mask, sizeof(mask));
	ip4addr_ntoa_r(netif_ip4_gw(netif), gateway, sizeof(gateway));
	platform_log("net: %s, address %s mask %s gateway %s", netif_is_up(netif) ? "up" : "down", address, mask, gateway);
}

static void link_callback(struct netif *netif)
{
	platform_log("net: cable %s", netif_is_link_up(netif) ? "connected" : "unplugged");
}

/* ---------- peers on this wire outside our subnet

System link through a bridge (XLink Kai, or two home networks' switches joined) puts consoles with addresses in
different subnets on one Ethernet. A packet for an address outside the subnet goes to the router, which isn't on the way
to a console on the same wire. So a console seen sending system link traffic (Halo's ports 5150-5152) from a private
or link-local address outside our subnet is kept as on this wire, and sent to directly (LWIP_HOOK_ETHARP_GET_GW: lwIP
asks for its card address with ARP, which it answers whatever the asker's subnet). Internet traffic comes from public
addresses, and through the router: never kept. */

#define ONLINK_PEERS 32

static volatile u32_t onlink_peers[ONLINK_PEERS];
static unsigned onlink_next;

static int private_or_link_local(u32_t address)
{
	unsigned a = address & 0xFF, b = (address >> 8) & 0xFF;

	return a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) || (a == 169 && b == 254);
}

const ip4_addr_t *oxbox_lwip_onlink_gateway(struct netif *netif, const ip4_addr_t *destination)
{
	u32_t address = ip4_addr_get_u32(destination);
	unsigned index;

	(void)netif;
	for (index = 0; index < ONLINK_PEERS; index++)
	{
		if (onlink_peers[index] == address)
			return destination;
	}
	return NULL;
}

#if defined(OXBOX_NET_TEST)
static void log_onlink_peer(void *context)
{
	u32_t source = (u32_t)context;

	platform_log("net: %u.%u.%u.%u is on this wire, outside our subnet: sent to directly", (unsigned)(source & 0xFF),
		(unsigned)(source >> 8 & 0xFF), (unsigned)(source >> 16 & 0xFF), (unsigned)(source >> 24));
}
#endif

/* the card's frames on their way to the stack (from its deferred call): system link senders noted */
static err_t input_with_peers(struct pbuf *p, struct netif *netif)
{
	const u8_t *frame = (const u8_t *)p->payload;

	if (p->len >= 42 && frame[12] == 0x08 && frame[13] == 0x00 && (frame[23] == 17 || frame[23] == 6))
	{
		unsigned header = (frame[14] & 0x0F) * 4;
		u32_t source;

		memcpy(&source, frame + 26, 4);
		if (p->len >= 14 + header + 4)
		{
			unsigned source_port = frame[14 + header] << 8 | frame[15 + header];
			unsigned destination_port = frame[16 + header] << 8 | frame[17 + header];
			u32_t mine = ip4_addr_get_u32(netif_ip4_addr(netif)), mask = ip4_addr_get_u32(netif_ip4_netmask(netif));

			if (((source_port >= 5150 && source_port <= 5152) || (destination_port >= 5150 && destination_port <= 5152)) &&
				private_or_link_local(source) && mine && (source & mask) != (mine & mask))
			{
				unsigned index;

				for (index = 0; index < ONLINK_PEERS && onlink_peers[index] != source; index++)
					;
				if (index == ONLINK_PEERS)
				{
					onlink_peers[onlink_next++ % ONLINK_PEERS] = source;
#if defined(OXBOX_NET_TEST)
					/* (logged from the stack's thread: this is the card's deferred call, where writing a file hangs
					the console) */
					tcpip_try_callback(log_onlink_peer, (void *)source);
#endif
				}
			}
		}
	}
	return tcpip_input(p, netif);
}

/* on the stack's thread, once it runs */
static void stack_ready(void *parameter)
{
	(void)parameter;
	if (!netif_add(&xbox_netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4, NULL, nvnetif_init, input_with_peers))
	{
		platform_log("net: the network card didn't start");
		stack_state = -1;
		return;
	}
	netif_set_hostname(&xbox_netif, "xbox-opence");
	netif_set_status_callback(&xbox_netif, status_callback);
	netif_set_link_callback(&xbox_netif, link_callback);
	netif_set_default(&xbox_netif);
	netif_set_up(&xbox_netif);
	dhcp_start(&xbox_netif);
	platform_log("net: card %02x:%02x:%02x:%02x:%02x:%02x, cable %s, DHCP started", xbox_netif.hwaddr[0],
		xbox_netif.hwaddr[1], xbox_netif.hwaddr[2], xbox_netif.hwaddr[3], xbox_netif.hwaddr[4], xbox_netif.hwaddr[5],
		netif_is_link_up(&xbox_netif) ? "connected" : "unplugged");
	stack_state = 2;
}

/* the console's address (0: none yet), and whether DHCP gave it */
int oxbox_lwip_address(unsigned long *address, int *dhcp)
{
	*address = 0;
	*dhcp = 0;
	if (stack_state != 2)
		return 0;
	*address = ip4_addr_get_u32(netif_ip4_addr(&xbox_netif));
	*dhcp = dhcp_supplied_address(&xbox_netif) != 0;
	return *address != 0;
}

const unsigned char *oxbox_lwip_mac(void)
{
	return stack_state == 2 ? xbox_netif.hwaddr : NULL;
}

int oxbox_lwip_card_up(void)
{
	return stack_state == 2;
}

/* whether the stack is up, waiting for it up to that long */
int oxbox_lwip_wait_up(unsigned long milliseconds)
{
	unsigned long waited = 0;

	while (stack_state == 1 && waited < milliseconds)
	{
		Sleep(10);
		waited += 10;
	}
	return stack_state == 2;
}

/* oxbox (v1.156): while the boot holds (the intro movie: oxbox_boot_frame, oxbox_sdk.c), the game's own start-up
(XNetStartup, WSAStartup, the address asked for) only notes that the stack is wanted; a socket asked for starts it at
once (oxbox_lwip_start) */
static int boot_held = 1, start_wanted;

void oxbox_lwip_start_soon(void)
{
	void oxbox_lwip_start(void);

	if (boot_held)
		start_wanted = 1;
	else
		oxbox_lwip_start();
}

void oxbox_lwip_release(void)
{
	void oxbox_lwip_start(void);

	boot_held = 0;
	if (start_wanted)
		oxbox_lwip_start();
}

void oxbox_lwip_start(void)
{
#if defined(OXBOX_LAB_NO_NET)
	/* (lab builds only: the network stack never starts, for measuring what its threads cost a frame) */
	return;
#endif
	if (stack_state)
		return;
	stack_state = 1;
	platform_log("net: starting lwIP (no XNet in this build)");
	tcpip_init(stack_ready, NULL);
}

/* ---------- the test builds' log: lwIP's counters and TCP connections, every 10 seconds */

#include "lwip/stats.h"
#include "lwip/priv/tcp_priv.h"

#if defined(OXBOX_LAB_NET_DETAIL)
static void log_tcp_pcb(void *context)
{
	struct tcp_pcb *pcb;
	int count = 0;

	(void)context;
	for (pcb = tcp_active_pcbs; pcb && count < 12; pcb = pcb->next, count++)
	{
		char local[16], remote[16];
		int unsent = 0, unacked = 0;
		struct tcp_seg *seg;

		for (seg = pcb->unsent; seg; seg = seg->next)
			unsent++;
		for (seg = pcb->unacked; seg; seg = seg->next)
			unacked++;
		ip4addr_ntoa_r(ip_2_ip4(&pcb->local_ip), local, sizeof(local));
		ip4addr_ntoa_r(ip_2_ip4(&pcb->remote_ip), remote, sizeof(remote));
		platform_log("net: tcp %s:%u-%s:%u state %d: unsent %d unacked %d (busy %d), snd_wnd %u snd_buf %u queue %u, "
			"rcv_wnd %u, nrtx %d rto %d persist %d, refused %d, ooseq %d", local, pcb->local_port, remote, pcb->remote_port,
			(int)pcb->state, unsent, unacked, pcb->unacked && pcb->unacked->p->ref > 1, (unsigned)pcb->snd_wnd,
			(unsigned)pcb->snd_buf, (unsigned)pcb->snd_queuelen, (unsigned)pcb->rcv_wnd, (int)pcb->nrtx, (int)pcb->rto,
			(int)pcb->persist_backoff, pcb->refused_data != NULL, pcb->ooseq != NULL);
	}
}
#endif

void oxbox_lwip_log_stats(void)
{
	if (stack_state != 2)
		return;
#if LWIP_STATS
	/* (v1.314: written when a drop or an error was counted since it last was, not every 10 s) */
	{
		static unsigned long said;
		unsigned long trouble = (unsigned long)lwip_stats.link.drop + lwip_stats.link.err + lwip_stats.ip.drop +
			lwip_stats.tcp.drop + lwip_stats.tcp.memerr + lwip_stats.udp.drop + lwip_stats.mem.err;

		if (trouble == said)
			goto tcp;
		said = trouble;
	}
	platform_log("net: link xmit %u recv %u drop %u err %u | ip drop %u | tcp xmit %u recv %u fw %u drop %u memerr %u | "
		"udp xmit %u recv %u drop %u | mem used %u max %u err %u", (unsigned)lwip_stats.link.xmit,
		(unsigned)lwip_stats.link.recv, (unsigned)lwip_stats.link.drop, (unsigned)lwip_stats.link.err,
		(unsigned)lwip_stats.ip.drop, (unsigned)lwip_stats.tcp.xmit, (unsigned)lwip_stats.tcp.recv,
		(unsigned)lwip_stats.tcp.fw, (unsigned)lwip_stats.tcp.drop, (unsigned)lwip_stats.tcp.memerr,
		(unsigned)lwip_stats.udp.xmit, (unsigned)lwip_stats.udp.recv, (unsigned)lwip_stats.udp.drop,
		(unsigned)lwip_stats.mem.used, (unsigned)lwip_stats.mem.max, (unsigned)lwip_stats.mem.err);
tcp:
#endif
#if defined(OXBOX_LAB_NET_DETAIL)
	/* (each TCP connection's line: lab builds only (v1.314)) */
	tcpip_callback(log_tcp_pcb, NULL);
#endif
	return;
}

#endif
