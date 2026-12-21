// SPDX-License-Identifier: GPL-2.0
/*
 * Host-side Wireless Ethernet Bridge (WET) for dhd.ko.
 *
 * In WET mode a radio joins another AP as an ordinary station and bridges
 * the LAN behind it. An 802.11 station can only send and receive frames
 * with its own MAC address, so everything crossing the radio is MAC-NATed:
 * outgoing frames get the station's address as their source (and as the
 * sender in ARP and the link-layer option in NDP), and incoming frames,
 * all addressed to the station, get their real LAN destination back from
 * an IP -> MAC table learned on the way out.
 *
 * On the R8000 none of that works as shipped. FreshTomato's SDK7 wlconf
 * turns WET on with dhd's host "wet" iovar, which this dhd.o (1.194.33)
 * accepts and ignores - it has no host WET code. The dongle's own WET
 * (`wl wet 1`) rewrites the ethernet source but not ARP, and passes
 * nothing back up (measured 2026-12-19: the AP learned the station's MAC
 * for the router's IP but the ARP payload still carried br0's MAC; the
 * dongle logged "wet_sta_find_mac: unable to find STA" for every LAN host).
 * So the dongle stays a plain station and the translation is done here, at
 * the shim's transmit and receive boundaries, switched by the same "wet"
 * iovar wlconf7 already sends.
 *
 * Covered: ARP, IPv4 (DHCP requests get the BOOTP broadcast flag so the
 * server's reply comes back broadcast, the way Broadcom's own WET does),
 * IPv6 with NDP's link-layer address options. Anything else keeps working
 * only for the router itself and broadcast/multicast.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/etherdevice.h>
#include <linux/if_arp.h>
#include <linux/if_ether.h>
#include <linux/ip.h>
#include <linux/ipv6.h>
#include <linux/udp.h>
#include <linux/icmpv6.h>
#include <linux/jiffies.h>
#include <linux/spinlock.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <net/ip6_checksum.h>
#include <net/ndisc.h>
#include <linux/unaligned.h>

#include "dhd_wet.h"

#define WET_MAX_DEVS	8
#define WET_ENTRIES	128
#define WET_AGE		(10 * 60 * HZ)

struct wet_entry {
	bool		v6;
	union {
		__be32		 ip4;
		struct in6_addr	 ip6;
	};
	u8		mac[ETH_ALEN];
	unsigned long	seen;
};

struct wet_dev {
	struct net_device *dev;
	spinlock_t	lock;
	int		n;
	struct wet_entry e[WET_ENTRIES];
};

static struct wet_dev *wet_devs[WET_MAX_DEVS];
static DEFINE_SPINLOCK(wet_devs_lock);

static struct wet_dev *wet_find(struct net_device *dev)
{
	int i;

	for (i = 0; i < WET_MAX_DEVS; i++) {
		struct wet_dev *w = READ_ONCE(wet_devs[i]);

		if (w && w->dev == dev)
			return w;
	}
	return NULL;
}

static void wet_set(struct net_device *dev, bool on)
{
	struct wet_dev *w, *nw = NULL;
	unsigned long flags;
	int i;

	if (on)
		nw = kzalloc(sizeof(*nw), GFP_KERNEL);

	spin_lock_irqsave(&wet_devs_lock, flags);
	w = wet_find(dev);
	if (on && !w && nw) {
		for (i = 0; i < WET_MAX_DEVS; i++) {
			if (!wet_devs[i]) {
				nw->dev = dev;
				spin_lock_init(&nw->lock);
				WRITE_ONCE(wet_devs[i], nw);
				nw = NULL;
				break;
			}
		}
	} else if (!on && w) {
		for (i = 0; i < WET_MAX_DEVS; i++)
			if (wet_devs[i] == w)
				WRITE_ONCE(wet_devs[i], NULL);
	} else {
		w = NULL;	/* nothing to free */
	}
	spin_unlock_irqrestore(&wet_devs_lock, flags);

	if (!on && w) {
		synchronize_net();	/* TX/RX paths may still hold it */
		kfree(w);
		netdev_info(dev, "dhd: host WET off\n");
	} else if (on && !nw) {
		netdev_info(dev, "dhd: host WET on\n");
	}
	kfree(nw);
}

void dhd_wet_dev_gone(struct net_device *dev)
{
	wet_set(dev, false);
}

void dhd_wet_exit(void)
{
	int i;

	for (i = 0; i < WET_MAX_DEVS; i++) {
		kfree(wet_devs[i]);
		wet_devs[i] = NULL;
	}
}

/* ---- the iovar ------------------------------------------------------- */

#define DHD_IOCTL_MAGIC	0x00444944
#define DHD_SET_VAR	3

/* Userspace's dhd_ioctl_t (32-bit ARM on both sides). */
struct wet_dhd_ioctl {
	u32	cmd;
	u32	buf;
	u32	len;
	u8	set;
	u32	used;
	u32	needed;
	u32	driver;
};

void dhd_wet_ioctl_snoop(struct net_device *dev, void __user *data)
{
	struct wet_dhd_ioctl ioc;
	char b[8];

	if (!data || copy_from_user(&ioc, data, sizeof(ioc)))
		return;
	if (ioc.driver != DHD_IOCTL_MAGIC || ioc.cmd != DHD_SET_VAR ||
	    ioc.len < sizeof(b) || !ioc.buf)
		return;
	if (copy_from_user(b, (void __user *)(unsigned long)ioc.buf, sizeof(b)))
		return;
	if (memcmp(b, "wet", 4))
		return;
	wet_set(dev, get_unaligned_le32(b + 4) != 0);
}

/* ---- the table ------------------------------------------------------- */

static void wet_learn(struct wet_dev *w, bool v6, const void *ip, const u8 *mac)
{
	struct wet_entry *e, *old = NULL;
	unsigned long flags;
	int i;

	spin_lock_irqsave(&w->lock, flags);
	for (i = 0; i < w->n; i++) {
		e = &w->e[i];
		if (e->v6 == v6 &&
		    (v6 ? ipv6_addr_equal(&e->ip6, ip) : e->ip4 == *(__be32 *)ip))
			goto found;
		if (!old || time_before(e->seen, old->seen))
			old = e;
	}
	if (w->n < WET_ENTRIES)
		e = &w->e[w->n++];
	else
		e = old;	/* table full: reuse the stalest */
	e->v6 = v6;
	if (v6)
		e->ip6 = *(struct in6_addr *)ip;
	else
		e->ip4 = *(__be32 *)ip;
found:
	ether_addr_copy(e->mac, mac);
	e->seen = jiffies;
	spin_unlock_irqrestore(&w->lock, flags);
}

static bool wet_lookup(struct wet_dev *w, bool v6, const void *ip, u8 *mac)
{
	unsigned long flags;
	bool hit = false;
	int i;

	spin_lock_irqsave(&w->lock, flags);
	for (i = 0; i < w->n; i++) {
		struct wet_entry *e = &w->e[i];

		if (e->v6 != v6 || time_after(jiffies, e->seen + WET_AGE))
			continue;
		if (v6 ? ipv6_addr_equal(&e->ip6, ip) : e->ip4 == *(__be32 *)ip) {
			ether_addr_copy(mac, e->mac);
			hit = true;
			break;
		}
	}
	spin_unlock_irqrestore(&w->lock, flags);
	return hit;
}

/* ---- transmit -------------------------------------------------------- */

struct wet_arp {
	struct arphdr	h;
	u8		sha[ETH_ALEN];
	__be32		spa;
	u8		tha[ETH_ALEN];
	__be32		tpa;
} __packed;

/* NDP: rewrite a source/target link-layer address option to <mac>. */
static void wet_ndp_tx(struct ipv6hdr *ip6, unsigned int plen, const u8 *mac)
{
	struct icmp6hdr *ic = (struct icmp6hdr *)(ip6 + 1);
	unsigned int off, hlen;
	u8 *opt;
	bool changed = false;

	if (ip6->nexthdr != IPPROTO_ICMPV6 || plen < sizeof(*ic))
		return;
	switch (ic->icmp6_type) {
	case NDISC_ROUTER_SOLICITATION:	hlen = 8;  break;
	case NDISC_ROUTER_ADVERTISEMENT:	hlen = 16; break;
	case NDISC_NEIGHBOUR_SOLICITATION:
	case NDISC_NEIGHBOUR_ADVERTISEMENT:	hlen = 24; break;
	default:				return;
	}
	for (off = hlen; off + 8 <= plen; off += opt[1] * 8) {
		opt = (u8 *)ic + off;
		if (!opt[1])
			return;			/* malformed */
		if ((opt[0] == ND_OPT_SOURCE_LL_ADDR ||
		     opt[0] == ND_OPT_TARGET_LL_ADDR) && opt[1] == 1) {
			ether_addr_copy(opt + 2, mac);
			changed = true;
		}
	}
	if (changed) {
		ic->icmp6_cksum = 0;
		ic->icmp6_cksum = csum_ipv6_magic(&ip6->saddr, &ip6->daddr, plen,
						  IPPROTO_ICMPV6,
						  csum_partial(ic, plen, 0));
	}
}

int dhd_wet_tx(struct net_device *dev, struct sk_buff *skb)
{
	struct wet_dev *w = wet_find(dev);
	const u8 *own = dev->dev_addr;
	struct ethhdr *eh;
	unsigned int hl;

	if (!w)
		return 0;
	if (skb->len < ETH_HLEN)
		return 1;
	/* Every header we may edit sits in the first 128 bytes. */
	if (skb_ensure_writable(skb, min_t(unsigned int, skb->len, 128)))
		return 1;

	eh = (struct ethhdr *)skb->data;
	if (ether_addr_equal(eh->h_source, own))
		return 0;	/* the radio's own traffic */

	switch (ntohs(eh->h_proto)) {
	case ETH_P_ARP: {
		struct wet_arp *a = (struct wet_arp *)(eh + 1);

		if (skb->len < ETH_HLEN + sizeof(*a) ||
		    a->h.ar_hrd != htons(ARPHRD_ETHER) ||
		    a->h.ar_pro != htons(ETH_P_IP) ||
		    a->h.ar_hln != ETH_ALEN || a->h.ar_pln != 4)
			break;
		if (a->spa)
			wet_learn(w, false, &a->spa, a->sha);
		if (ether_addr_equal(a->sha, eh->h_source))
			ether_addr_copy(a->sha, own);
		break;
	}
	case ETH_P_IP: {
		struct iphdr *ip = (struct iphdr *)(eh + 1);

		if (skb->len < ETH_HLEN + sizeof(*ip) || ip->version != 4)
			break;
		hl = ip->ihl * 4;
		if (ip->saddr)
			wet_learn(w, false, &ip->saddr, eh->h_source);
		/* DHCP client -> server: ask for a broadcast reply, which is
		 * the only kind that can reach a host behind a station. */
		if (ip->protocol == IPPROTO_UDP &&
		    skb->len >= ETH_HLEN + hl + sizeof(struct udphdr) + 12 &&
		    !(ip->frag_off & htons(IP_MF | IP_OFFSET))) {
			struct udphdr *uh = (struct udphdr *)((u8 *)ip + hl);

			if (uh->source == htons(68) && uh->dest == htons(67)) {
				u8 *bootp = (u8 *)(uh + 1);

				bootp[10] |= 0x80;	/* flags: broadcast */
				uh->check = 0;		/* optional over IPv4 */
			}
		}
		break;
	}
	case ETH_P_IPV6: {
		struct ipv6hdr *ip6 = (struct ipv6hdr *)(eh + 1);
		unsigned int plen;

		if (skb->len < ETH_HLEN + sizeof(*ip6))
			break;
		plen = ntohs(ip6->payload_len);
		if (!ipv6_addr_any(&ip6->saddr))
			wet_learn(w, true, &ip6->saddr, eh->h_source);
		if (skb->len >= ETH_HLEN + sizeof(*ip6) + plen &&
		    ETH_HLEN + sizeof(*ip6) + plen <= skb_headlen(skb))
			wet_ndp_tx(ip6, plen, own);
		break;
	}
	}

	ether_addr_copy(eh->h_source, own);
	return 0;
}

/* ---- receive --------------------------------------------------------- */

void dhd_wet_rx(struct net_device *dev, struct sk_buff *skb)
{
	struct wet_dev *w = wet_find(dev);
	struct ethhdr *eh;
	u8 mac[ETH_ALEN];
	bool hit = false;

	if (!w || !skb_mac_header_was_set(skb))
		return;
	eh = eth_hdr(skb);
	if (!ether_addr_equal(eh->h_dest, dev->dev_addr))
		return;		/* broadcast/multicast go everywhere as they are */

	switch (ntohs(eh->h_proto)) {
	case ETH_P_ARP: {
		struct wet_arp *a = (struct wet_arp *)skb->data;

		if (!pskb_may_pull(skb, sizeof(*a)) ||
		    a->h.ar_hln != ETH_ALEN || a->h.ar_pln != 4)
			return;
		a = (struct wet_arp *)skb->data;
		eh = eth_hdr(skb);
		hit = wet_lookup(w, false, &a->tpa, mac);
		if (hit && ether_addr_equal(a->tha, dev->dev_addr))
			ether_addr_copy(a->tha, mac);
		break;
	}
	case ETH_P_IP: {
		struct iphdr *ip;

		if (!pskb_may_pull(skb, sizeof(*ip)))
			return;
		ip = (struct iphdr *)skb->data;
		eh = eth_hdr(skb);
		hit = wet_lookup(w, false, &ip->daddr, mac);
		break;
	}
	case ETH_P_IPV6: {
		struct ipv6hdr *ip6;

		if (!pskb_may_pull(skb, sizeof(*ip6)))
			return;
		ip6 = (struct ipv6hdr *)skb->data;
		eh = eth_hdr(skb);
		hit = wet_lookup(w, true, &ip6->daddr, mac);
		break;
	}
	}

	if (hit) {
		ether_addr_copy(eh->h_dest, mac);
		skb->pkt_type = PACKET_OTHERHOST;
	}
}
