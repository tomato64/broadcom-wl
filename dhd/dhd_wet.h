/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Host-side Wireless Ethernet Bridge (WET) for dhd.ko. See dhd_wet.c.
 */
#ifndef DHD_WET_H
#define DHD_WET_H

#include <linux/netdevice.h>
#include <linux/skbuff.h>

/* Watch a SIOCDEVPRIVATE for dhd's "wet" iovar (wlconf7 sets it). */
void dhd_wet_ioctl_snoop(struct net_device *dev, void __user *data);

/* Outgoing frame, ->data at the ethernet header. Nonzero: drop it. */
int dhd_wet_tx(struct net_device *dev, struct sk_buff *skb);

/* Incoming frame, after eth_type_trans(). */
void dhd_wet_rx(struct net_device *dev, struct sk_buff *skb);

void dhd_wet_dev_gone(struct net_device *dev);
void dhd_wet_exit(void);

#endif /* DHD_WET_H */
