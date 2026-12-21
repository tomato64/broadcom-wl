/*
 * Emit struct offsets without linking or running anything, using the same trick
 * the kernel uses for asm-offsets.h: put the value into an assembler string
 * with an "i" (immediate) constraint, compile to assembly, and parse it out.
 * Works cross-compiled, which matters - offsets are for 32-bit ARM, so they
 * cannot be measured with the host compiler.
 */

#include <linux/version.h>
#include <linux/skbuff.h>
#include <linux/netdevice.h>
#include <linux/timer.h>
#include <linux/interrupt.h>
#include <linux/moduleparam.h>
#include <linux/pci.h>
#include <asm/outercache.h>
#include <linux/slab.h>
#include <linux/semaphore.h>
#include <linux/completion.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <linux/kfifo.h>
#include <linux/notifier.h>
#include <linux/sched.h>
#include <asm/thread_info.h>
#include <asm/memory.h>

#define EMIT(tag, val) \
	asm volatile("\n@@@ " tag " %0" : : "i" (val))
#define SIZE(type)         EMIT(#type ".sizeof", sizeof(type))
#define OFF(type, member)  EMIT(#type "." #member, offsetof(type, member))

void wl_shadow_probe(void);
void wl_shadow_probe(void)
{
	/* ---- struct sk_buff: the per-packet hot path ---- */
	SIZE(struct sk_buff);
	OFF(struct sk_buff, next);
	OFF(struct sk_buff, prev);
	OFF(struct sk_buff, sk);
	OFF(struct sk_buff, dev);
	OFF(struct sk_buff, cb);
	OFF(struct sk_buff, len);
	OFF(struct sk_buff, data_len);
	OFF(struct sk_buff, mac_len);
	OFF(struct sk_buff, hdr_len);
	OFF(struct sk_buff, protocol);
	OFF(struct sk_buff, priority);
	OFF(struct sk_buff, head);
	OFF(struct sk_buff, data);
	OFF(struct sk_buff, tail);
	OFF(struct sk_buff, end);
	OFF(struct sk_buff, truesize);
	OFF(struct sk_buff, users);
	OFF(struct sk_buff, destructor);
	/* dhd.o reads skb_mac_header() inline (2.6.36: a pointer, set by
	 * eth_type_trans()) to find the event header on RX. */
	OFF(struct sk_buff, transport_header);
	OFF(struct sk_buff, network_header);
	OFF(struct sk_buff, mac_header);
#if LINUX_VERSION_CODE < KERNEL_VERSION(3,0,0)
	/* FreshTomato patches both into 2.6.36's sk_buff for Broadcom CTF:
	 * pktc_flags is a Broadcom addition, sp is the XFRM secpath pointer
	 * that CTFMAPPTR() reuses. Neither exists in 6.12. */
	OFF(struct sk_buff, pktc_flags);
	OFF(struct sk_buff, sp);
	OFF(struct sk_buff, ctfpool);
	OFF(struct sk_buff, ctf_ipc_txif);
#ifdef BCMFA
	OFF(struct sk_buff, napt_idx);
	OFF(struct sk_buff, napt_flags);
#endif
#ifdef CTF_PPPOE
	OFF(struct sk_buff, ctf_pppoe_cb);
#endif
	OFF(struct sk_buff, pktc_cb);
	OFF(struct sk_buff, tstamp);
#endif

	/* ---- struct net_device ---- */
	SIZE(struct net_device);
	OFF(struct net_device, name);
	OFF(struct net_device, mtu);
	OFF(struct net_device, flags);
	/* priv_flags is a bit-field in 6.12 - offsetof is illegal on it. If the
	 * blob turns out to touch it, that needs handling by hand. */
	OFF(struct net_device, features);
	OFF(struct net_device, type);
	OFF(struct net_device, hard_header_len);
	OFF(struct net_device, addr_len);
	OFF(struct net_device, dev_addr);
	OFF(struct net_device, netdev_ops);
	OFF(struct net_device, watchdog_timeo);
	OFF(struct net_device, needed_headroom);
	OFF(struct net_device, needed_tailroom);
	OFF(struct net_device, ifindex);
	OFF(struct net_device, base_addr);
	OFF(struct net_device, irq);
	OFF(struct net_device, mem_start);
	OFF(struct net_device, mem_end);
	OFF(struct net_device, dev_addr);
	OFF(struct net_device, ethtool_ops);
	OFF(struct net_device, _tx);
	OFF(struct net_device, dev);		/* embedded struct device */
	OFF(struct net_device, uc);		/* netdev_hw_addr_list */
	OFF(struct net_device, mc);
	OFF(struct net_device, promiscuity);
	OFF(struct net_device, allmulti);

	/* The blob's SET_NETDEV_DEV writes at net_device+656+0, so confirm that
	 * struct device's first member really is ->parent. */
	OFF(struct device, parent);

	/* ---- struct netdev_queue: the blob reaches through _tx into it ---- */
	SIZE(struct netdev_queue);
	OFF(struct netdev_queue, state);
	OFF(struct netdev_queue, qdisc);
	OFF(struct netdev_queue, dev);

	/* ---- struct net_device_ops: laid out per 2.6.36 in the blob ---- */
	SIZE(struct net_device_ops);
	OFF(struct net_device_ops, ndo_open);
	OFF(struct net_device_ops, ndo_stop);
	OFF(struct net_device_ops, ndo_start_xmit);
	OFF(struct net_device_ops, ndo_set_mac_address);
	OFF(struct net_device_ops, ndo_do_ioctl);
	OFF(struct net_device_ops, ndo_get_stats);
#if LINUX_VERSION_CODE < KERNEL_VERSION(3,1,0)
	OFF(struct net_device_ops, ndo_set_multicast_list);	/* -> ndo_set_rx_mode */
#endif

	/* Does net_device_stats need translating, or will a copy do? */
	SIZE(struct net_device_stats);
	OFF(struct net_device_stats, rx_packets);
	OFF(struct net_device_stats, tx_packets);
	OFF(struct net_device_stats, rx_bytes);
	OFF(struct net_device_stats, tx_bytes);
	OFF(struct net_device_stats, multicast);
	OFF(struct net_device_stats, tx_compressed);

	/* ---- struct timer_list ---- */
	SIZE(struct timer_list);
	OFF(struct timer_list, entry);
	OFF(struct timer_list, expires);
	OFF(struct timer_list, function);
#if LINUX_VERSION_CODE < KERNEL_VERSION(4,15,0)
	OFF(struct timer_list, data);	/* removed in 4.15 */
#endif

	/* ---- struct tasklet_struct: the blob embeds one and calls
	 * tasklet_init/__tasklet_schedule/tasklet_kill on it ---- */
	SIZE(struct tasklet_struct);
	OFF(struct tasklet_struct, next);
	OFF(struct tasklet_struct, state);
	OFF(struct tasklet_struct, count);
	OFF(struct tasklet_struct, func);
	OFF(struct tasklet_struct, data);

	/* ---- struct outer_cache_fns: the blob calls through it by offset ---- */
	SIZE(struct outer_cache_fns);
	OFF(struct outer_cache_fns, inv_range);
	OFF(struct outer_cache_fns, clean_range);
	OFF(struct outer_cache_fns, flush_range);
#ifdef CONFIG_OUTER_CACHE_SYNC
	OFF(struct outer_cache_fns, sync);
#endif
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3,0,0)
	OFF(struct outer_cache_fns, flush_all);
	OFF(struct outer_cache_fns, disable);
#endif

	/* ---- struct pci_driver: the blob hands one to __pci_register_driver,
	 * which reads ->name and the embedded ->driver at this kernel's
	 * offsets. 2.6.36 had a struct list_head at the front. ---- */
	SIZE(struct pci_driver);
	OFF(struct pci_driver, name);
	OFF(struct pci_driver, id_table);
	OFF(struct pci_driver, probe);
	OFF(struct pci_driver, remove);
	OFF(struct pci_driver, suspend);
	OFF(struct pci_driver, resume);
	OFF(struct pci_driver, shutdown);
	OFF(struct pci_driver, err_handler);
	OFF(struct pci_driver, driver);
	SIZE(struct pci_device_id);

	/* ---- struct pci_dev: wl_pci_probe reads six fields out of it ---- */
	SIZE(struct pci_dev);
	OFF(struct pci_dev, bus);
	OFF(struct pci_dev, devfn);
	OFF(struct pci_dev, vendor);
	OFF(struct pci_dev, device);
	OFF(struct pci_dev, irq);
	OFF(struct pci_dev, resource);
	OFF(struct pci_dev, dev);
	SIZE(struct resource);
	OFF(struct resource, start);
	OFF(struct resource, end);
	OFF(struct resource, flags);
	SIZE(struct pci_bus);
	OFF(struct pci_bus, number);
	SIZE(struct device_driver);
	OFF(struct device_driver, name);

	/* ---- struct kernel_param: the blob ships a 2.6.36-laid-out __param
	 * section, and the loader walks it with this kernel's layout. ---- */
	SIZE(struct kernel_param);
	OFF(struct kernel_param, name);
	OFF(struct kernel_param, ops);
	OFF(struct kernel_param, perm);
	SIZE(struct kernel_param_ops);
	OFF(struct kernel_param_ops, set);
	OFF(struct kernel_param_ops, get);
	OFF(struct kernel_param_ops, free);

	/* netdev_priv() is inlined into the blob, so where the private area
	 * starts is itself part of the ABI. */
	EMIT("NETDEV_ALIGN", NETDEV_ALIGN);

#ifdef DHD_PROBE
	/* ---- added for dhd.o ----------------------------------------- */

	/* dhd relies on dev->destructor = free_netdev to free an
	 * unregistered interface; it never calls free_netdev() after
	 * unregister_netdev(). */
	OFF(struct net_device, destructor);

#ifdef CTFMAP
	/* 7.x moved CTFMAPPTR() off ->sp onto a field of its own. */
	OFF(struct sk_buff, ctfmap);
#endif

	/* The blob open-codes `current`, in_interrupt() and access_ok()
	 * as loads from the thread_info at the bottom of the 8K stack.
	 * 6.12 ARM keeps thread_info in task_struct (THREAD_INFO_IN_TASK),
	 * so those loads hit raw stack memory - see dhd_shim_ti.c. */
	EMIT("THREAD_SIZE", THREAD_SIZE);
	EMIT("TASK_SIZE", TASK_SIZE);
	OFF(struct thread_info, flags);
	OFF(struct thread_info, preempt_count);
	OFF(struct thread_info, addr_limit);
	OFF(struct thread_info, task);
	OFF(struct task_struct, state);
	OFF(struct task_struct, lock_depth);

	/* kmalloc() of a constant size is inlined into the blob as
	 * kmem_cache_alloc(&kmalloc_caches[index]) - an array of structs in
	 * 2.6.36 SLUB, so the index is offset / sizeof. */
	SIZE(struct kmem_cache);
	EMIT("KMALLOC_CACHES", SLUB_PAGE_SHIFT);
	EMIT("GFP_KERNEL", GFP_KERNEL);
	EMIT("GFP_ATOMIC", GFP_ATOMIC);
	EMIT("__GFP_WAIT", __GFP_WAIT);
	EMIT("__GFP_ZERO", __GFP_ZERO);

	/* Structs the blob initialises inline and the kernel then uses. */
	SIZE(struct semaphore);
	OFF(struct semaphore, count);
	OFF(struct semaphore, wait_list);
	SIZE(struct completion);
	OFF(struct completion, wait);
	SIZE(wait_queue_head_t);
	OFF(wait_queue_head_t, task_list);
	SIZE(wait_queue_t);
	OFF(wait_queue_t, flags);
	OFF(wait_queue_t, private);
	OFF(wait_queue_t, func);
	OFF(wait_queue_t, task_list);
	SIZE(struct work_struct);
	OFF(struct work_struct, data);
	OFF(struct work_struct, entry);
	OFF(struct work_struct, func);
	SIZE(struct __kfifo);
	SIZE(struct notifier_block);
	OFF(struct notifier_block, notifier_call);
	OFF(struct notifier_block, next);
	OFF(struct notifier_block, priority);
	SIZE(struct sched_param);
	EMIT("IRQF_SHARED", IRQF_SHARED);
	EMIT("IRQF_DISABLED", IRQF_DISABLED);
	EMIT("TASK_INTERRUPTIBLE", TASK_INTERRUPTIBLE);
	EMIT("TASK_UNINTERRUPTIBLE", TASK_UNINTERRUPTIBLE);
#endif /* DHD_PROBE */
}
