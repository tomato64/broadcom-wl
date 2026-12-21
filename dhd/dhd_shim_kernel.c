// SPDX-License-Identifier: GPL-2.0
/*
 * dhd.ko: kernel APIs dhd.o imports that 6.12 removed, renamed, turned into
 * macros, or changed the ABI of - other than the ones that depend on the
 * current task (dhd_shim_ti.c) and the shadowed structs (../wl_shadow_*.c).
 *
 * Each of these is reached by objcopy --redefine-sym (dhd/Makefile), never
 * by defining the kernel's own name, unless noted: names that 6.12 does not
 * export at all are defined directly, exactly as ../wl_shim_removed.c does
 * for wl.ko.
 */

/* Static inlines in 6.12 that we must provide as real symbols. */
#define schedule_work		wl_hidden_schedule_work
#define dev_get_drvdata		wl_hidden_dev_get_drvdata
#define dev_set_drvdata		wl_hidden_dev_set_drvdata
#define __copy_from_user	wl_hidden___copy_from_user
#define __copy_to_user		wl_hidden___copy_to_user

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/mm.h>
#include <linux/jiffies.h>
#include <linux/interrupt.h>
#include <linux/workqueue.h>
#include <linux/hashtable.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/skbuff.h>
#include <linux/pci.h>
#include <linux/uaccess.h>
#include <linux/bitops.h>
#include <linux/io.h>
#include <linux/fs.h>
#include <linux/err.h>
#include <linux/notifier.h>

#include "shadow/offsets-2.6.36.h"
#include "wl_blob_ctx.h"
#include "wl_shadow.h"
#include "wl_shadow_netdev.h"
#include "wl_shadow_pci.h"
#include "wl_shadow_skb.h"
#include "dhd_shim.h"

#undef __copy_from_user
#undef __copy_to_user

/* ---- memory --------------------------------------------------------- */

/*
 * 2.6.36 GFP bits mean something else today (GFP_KERNEL was 0xd0, now
 * 0xcc0), so the blob's flags are reinterpreted rather than passed on.
 *
 * Every allocation the blob makes directly is small and most come from
 * places it believed could sleep - judged by its own inline in_atomic(),
 * which on 2.6.36 PREEMPT saw spinlocks and here (PREEMPT_NONE, snapshot
 * preempt_count) cannot. So it never gets to sleep here: GFP_ATOMIC, plus
 * zeroing if it asked for that.
 */
static gfp_t wl_gfp_from_236(unsigned int flags236)
{
	gfp_t gfp = GFP_ATOMIC;

	if (flags236 & WL236___GFP_ZERO)
		gfp |= __GFP_ZERO;
	return gfp;
}

void *wl_shim___kmalloc(size_t size, unsigned int flags236)
{
	return kmalloc(size, wl_gfp_from_236(flags236));
}

/*
 * kmalloc() of a compile-time size was inlined into the blob as
 * kmem_cache_alloc(&kmalloc_caches[i], flags) - 2.6.36 SLUB's array of
 * struct kmem_cache, 140 bytes each in FreshTomato's config. The blob's
 * reference to kmalloc_caches is rerouted to this array of the same shape,
 * so the pointer it passes identifies the size class by its offset alone.
 * Nothing in it is ever read.
 */
u8 wl_shim_kmalloc_caches[WL236_KMALLOC_CACHES * WL236_KMEM_CACHE_SIZEOF] __aligned(8);

void *wl_shim_kmem_cache_alloc(void *cachep, unsigned int flags236)
{
	unsigned long off = (u8 *)cachep - wl_shim_kmalloc_caches;
	unsigned int idx;
	size_t size;

	if ((u8 *)cachep < wl_shim_kmalloc_caches ||
	    off >= sizeof(wl_shim_kmalloc_caches) ||
	    off % WL236_KMEM_CACHE_SIZEOF) {
		pr_err("dhd: kmem_cache_alloc(%px) is not one of the blob's kmalloc caches\n",
		       cachep);
		return NULL;
	}

	/* 2.6.36 kmalloc_index(): 1 and 2 are the 96- and 192-byte caches. */
	idx = off / WL236_KMEM_CACHE_SIZEOF;
	size = idx == 1 ? 96 : idx == 2 ? 192 : (size_t)1 << idx;
	return kmalloc(size, wl_gfp_from_236(flags236));
}

/* ARM's __memzero went away with the ARM string-op rework. */
void __memzero(void *ptr, __kernel_size_t n)
{
	memset(ptr, 0, n);
}

/* ---- removed or inlined since 2.6.36 -------------------------------- */

void warn_slowpath_null(const char *file, const int line)
{
	printk(KERN_WARNING "dhd: WARN at %s:%d\n", file, line);
	dump_stack();
}

void __iomem *__arm_ioremap(phys_addr_t phys_addr, size_t size, unsigned int mtype)
{
	return ioremap(phys_addr, size);
}

void __iounmap(volatile void __iomem *addr)
{
	iounmap((void __iomem *)addr);
}

unsigned long __copy_from_user(void *to, const void __user *from, unsigned long n)
{
	return raw_copy_from_user(to, from, n);
}

unsigned long __copy_to_user(void __user *to, const void *from, unsigned long n)
{
	return raw_copy_to_user(to, from, n);
}

/* An inline over __msecs_to_jiffies() in 6.12. */
unsigned long wl_shim_msecs_to_jiffies(const unsigned int m)
{
	return __msecs_to_jiffies(m);
}

/*
 * ARM's little-endian bit helpers, which are also how the blob open-codes
 * netif_{stop,wake,start}_queue() on ->_tx[0].state - so the shadow queue
 * gets first refusal, as in ../wl_shim_removed.c. _clear_bit_le is dhd.o's
 * addition (dhd_open() starts the queue).
 */
void _set_bit_le(int nr, volatile unsigned long *p)
{
	if (wl_shadow_netdev_txq_bitop(nr, p, 0, NULL))
		return;
	set_bit(nr, p);
}

void _clear_bit_le(int nr, volatile unsigned long *p)
{
	if (wl_shadow_netdev_txq_bitop(nr, p, 3, NULL))
		return;
	clear_bit(nr, p);
}

int _test_and_set_bit_le(int nr, volatile unsigned long *p)
{
	int old;

	if (wl_shadow_netdev_txq_bitop(nr, p, 1, &old))
		return old;
	return test_and_set_bit(nr, p);
}

int _test_and_clear_bit_le(int nr, volatile unsigned long *p)
{
	int old;

	if (wl_shadow_netdev_txq_bitop(nr, p, 2, &old))
		return old;
	return test_and_clear_bit(nr, p);
}

/* ---- work items ----------------------------------------------------- */

/*
 * The blob open-codes 2.6.36's INIT_WORK, which leaves ->data at 0x300 -
 * a non-zero "disable depth" to 6.12, so queue_work_on() silently refuses
 * it. Same fix as ../wl_shim_removed.c, which explains it at length.
 */
static_assert(sizeof(struct work_struct) == WL236_WORK_STRUCT_SIZEOF &&
	      offsetof(struct work_struct, func) == WL236_WORK_STRUCT_FUNC,
	      "work_struct is used in place, so must match exactly");

static void wl_fixup_work_data(struct work_struct *work)
{
	unsigned long data = atomic_long_read(&work->data);

	if (data & WORK_STRUCT_PWQ)
		return;
	if (!(data & WORK_OFFQ_DISABLE_MASK))
		return;
	atomic_long_set(&work->data, (unsigned long)WORK_STRUCT_NO_POOL);
}

/*
 * The work function is the blob's, and it runs blob code that reads the
 * fake thread_info - dhd_deferred_work_handler() ends up in
 * dhd_os_ioctl_resp_wait(), which builds a wait queue entry from `current`.
 * So ->func is swapped for a trampoline, the blob's own kept in a side
 * table keyed on the work item. dhd.o has a single persistent work item
 * (its deferred-work queue), so the table stays tiny.
 */
struct wl_work_map {
	struct hlist_node	link;
	struct work_struct	*work;
	work_func_t		func;
};

static DEFINE_HASHTABLE(wl_work_ht, 3);
static DEFINE_SPINLOCK(wl_work_lock);

static struct wl_work_map *wl_work_find(struct work_struct *work)
{
	struct wl_work_map *m;

	hash_for_each_possible(wl_work_ht, m, link, (unsigned long)work)
		if (m->work == work)
			return m;
	return NULL;
}

static void wl_work_tramp(struct work_struct *work)
{
	struct wl_work_map *m;
	work_func_t fn = NULL;
	unsigned long flags;
	WL_BLOB_DECL

	spin_lock_irqsave(&wl_work_lock, flags);
	m = wl_work_find(work);
	if (m)
		fn = m->func;
	spin_unlock_irqrestore(&wl_work_lock, flags);

	if (!fn) {
		pr_warn_once("dhd: work %px ran with no handler\n", work);
		return;
	}
	WL_BLOB_ENTER();
	fn(work);
	WL_BLOB_EXIT();
}

#undef schedule_work
int schedule_work(struct work_struct *work)
{
	unsigned long flags;
	struct wl_work_map *m;

	wl_fixup_work_data(work);

	if (work->func != wl_work_tramp) {
		spin_lock_irqsave(&wl_work_lock, flags);
		m = wl_work_find(work);
		if (!m) {
			m = kmalloc(sizeof(*m), GFP_ATOMIC);
			if (m) {
				m->work = work;
				hash_add(wl_work_ht, &m->link, (unsigned long)work);
			}
		}
		if (m) {
			/* The blob may re-INIT_WORK with a new function. */
			m->func = work->func;
			work->func = wl_work_tramp;
		}
		spin_unlock_irqrestore(&wl_work_lock, flags);
		if (!m)
			pr_err("dhd: no memory to bracket work %px; running it bare\n", work);
	}
	return queue_work_on(WORK_CPU_UNBOUND, system_wq, work);
}

bool wl_shim_cancel_work_sync(struct work_struct *work)
{
	wl_fixup_work_data(work);
	return cancel_work_sync(work);
}

void wl_shim_work_exit(void)
{
	struct wl_work_map *m;
	struct hlist_node *tmp;
	int bkt;

	hash_for_each_safe(wl_work_ht, bkt, tmp, m, link) {
		hash_del(&m->link);
		kfree(m);
	}
}

/* ---- interrupts ----------------------------------------------------- */

/*
 * The blob's ISR runs blob code, so it is bracketed like every other entry.
 * One wrapper per registration; the blob's dev_id stays the identity it
 * frees by. Flags: 2.6.36's IRQF_DISABLED (0x20) no longer exists - every
 * handler runs with interrupts off now - and IRQF_SHARED (0x80) is
 * unchanged, which matters: on the R8000 the two radios behind the PEX8603
 * share one line.
 */
struct wl_irq_map {
	struct list_head	link;
	unsigned int		irq;
	void			*blob_dev;
	irq_handler_t		handler;
};

static LIST_HEAD(wl_irqs);
static DEFINE_MUTEX(wl_irq_mutex);

static irqreturn_t wl_irq_tramp(int irq, void *arg)
{
	struct wl_irq_map *m = arg;
	irqreturn_t ret;
	WL_BLOB_DECL

	WL_BLOB_ENTER();
	ret = m->handler(irq, m->blob_dev);
	WL_BLOB_EXIT();
	return ret;
}

int wl_shim_request_threaded_irq(unsigned int irq, irq_handler_t handler,
				 irq_handler_t thread_fn, unsigned long flags236,
				 const char *name, void *dev)
{
	struct wl_irq_map *m;
	unsigned long flags = 0;
	int ret;

	if (thread_fn) {
		pr_err("dhd: threaded irq handlers are not bracketed; refusing\n");
		return -EINVAL;
	}
	if (flags236 & WL236_IRQF_SHARED)
		flags |= IRQF_SHARED;

	m = kzalloc(sizeof(*m), GFP_KERNEL);
	if (!m)
		return -ENOMEM;
	m->irq = irq;
	m->blob_dev = dev;
	m->handler = handler;

	ret = request_irq(irq, wl_irq_tramp, flags, name, m);
	if (ret) {
		kfree(m);
		return ret;
	}
	mutex_lock(&wl_irq_mutex);
	list_add(&m->link, &wl_irqs);
	mutex_unlock(&wl_irq_mutex);
	return 0;
}

void wl_shim_free_irq(unsigned int irq, void *dev)
{
	struct wl_irq_map *m, *found = NULL;

	mutex_lock(&wl_irq_mutex);
	list_for_each_entry(m, &wl_irqs, link) {
		if (m->irq == irq && m->blob_dev == dev) {
			found = m;
			list_del(&m->link);
			break;
		}
	}
	mutex_unlock(&wl_irq_mutex);

	if (!found) {
		pr_warn("dhd: free_irq(%u, %px) for an irq we never registered\n", irq, dev);
		return;
	}
	free_irq(irq, found);
	kfree(found);
}

/* ---- notifiers ------------------------------------------------------ */

/*
 * Both are left unregistered, deliberately.
 *
 * The inet6addr callback reads a struct inet6_ifaddr at 2.6.36 offsets and
 * follows ->idev->dev to a real net_device: shadowing that is real work for
 * a feature this router does not use (neighbour-discovery offload, STA mode
 * only).
 *
 * The reboot callback tears the driver down at reboot. CFE resets the PCIe
 * endpoints on the way back up regardless.
 */
int wl_shim_register_inet6addr_notifier(struct notifier_block *nb)
{
	return 0;
}

int wl_shim_unregister_inet6addr_notifier(struct notifier_block *nb)
{
	return 0;
}

int wl_shim_register_reboot_notifier(struct notifier_block *nb)
{
	return 0;
}

int wl_shim_unregister_reboot_notifier(struct notifier_block *nb)
{
	return 0;
}

/* ---- the "wifi platform" probe -------------------------------------- */

/*
 * dhd_wifi_platform_register_drv() looks for an Android-style
 * "bcmdhd_wlan"/"bcm4329_wlan" platform device with bus_find_device(), and
 * with neither present allocates a default adapter and goes straight to
 * dhd_bus_register() - the PCIe path. That is what FreshTomato does and
 * what we want. Answering "none" here also keeps the blob's match callback,
 * which reads struct platform_device at 2.6.36 offsets, from ever running
 * on a 6.12 device.
 */
struct device *wl_shim_bus_find_device(const struct bus_type *bus, struct device *start,
				       void *data, void *match)
{
	return NULL;
}

int wl_shim_platform_driver_register(void *drv)
{
	pr_warn("dhd: platform_driver_register() reached; there is no platform device\n");
	return -ENODEV;
}

void wl_shim_platform_driver_unregister(void *drv)
{
}

void *wl_shim_platform_get_resource_byname(void *pdev, unsigned int type, const char *name)
{
	return NULL;
}

/* ---- firmware/nvram files ------------------------------------------- */

/*
 * Only reached with firmware_path=/nvram_path= set. The firmware is built
 * into dhd.o, and dhd_os_get_image_block() reads struct file at 2.6.36
 * offsets, so file loading is refused outright rather than half-working.
 */
void *wl_shim_filp_open(const char *name, int flags, umode_t mode)
{
	pr_err("dhd: refusing to open %s: only the built-in firmware is supported\n",
	       name ? name : "(null)");
	return ERR_PTR(-ENOENT);
}

int wl_shim_filp_close(void *f, void *id)
{
	return 0;
}

int wl_shim_kernel_read(void *f, loff_t off, char *buf, unsigned long count)
{
	return -EIO;
}

/* ---- packets and devices -------------------------------------------- */

/* 2.6.36: alloc_etherdev_mq(sizeof_priv, queue_count) */
void *wl_shim_alloc_etherdev_mq(int sizeof_priv, unsigned int queue_count)
{
	return wl_shim_alloc_netdev_mq(sizeof_priv, "eth%d", ether_setup, queue_count);
}

/* netif_rx_ni() was folded into netif_rx() in 5.18, which takes any context. */
int wl_shim_netif_rx_ni(void *blob_skb)
{
	return wl_shim_netif_rx(blob_skb);
}

/*
 * dhd_start_xmit_try() frees the packet it was handed on its error paths -
 * the shadow wl_tramp_start_xmit() made. An inline in 6.12 as well.
 */
void wl_shim_dev_kfree_skb_any(void *blob_skb)
{
	struct sk_buff *real = wl_skb_unwrap(blob_skb);

	if (!real) {
		pr_err_once("dhd: dev_kfree_skb_any(%px) is not a shadow; leaking it\n",
			    blob_skb);
		return;
	}
	wl_skb_shadow_put(blob_skb);
	dev_kfree_skb_any(real);
}

/*
 * dev_{get,set}_drvdata(&pdev->dev): with pdev our shadow, that is a 2.6.36
 * struct device inside the shadow, so the value is kept beside it. Anything
 * else would be a real device; the blob has none, so say so.
 */
#undef dev_get_drvdata
#undef dev_set_drvdata
void *dev_get_drvdata(const struct device *dev)
{
	struct wl_pci_dev_shadow *sh = wl_pci_shadow_of_embedded_dev(dev);

	if (sh)
		return sh->blob_drvdata;
	pr_err_once("dhd: dev_get_drvdata(%px) is not a pci_dev shadow\n", dev);
	return NULL;
}

void dev_set_drvdata(struct device *dev, void *data)
{
	struct wl_pci_dev_shadow *sh = wl_pci_shadow_of_embedded_dev(dev);

	if (sh)
		sh->blob_drvdata = data;
	else
		pr_err_once("dhd: dev_set_drvdata(%px) is not a pci_dev shadow\n", dev);
}

/* PCI power management: only the suspend/resume paths, which this router
 * never takes. Unwrapped and forwarded anyway. */
int wl_shim_pci_save_state(void *blob_pdev)
{
	struct pci_dev *real = wl_pci_dev_real(blob_pdev);

	return real ? pci_save_state(real) : -ENODEV;
}

void wl_shim_pci_restore_state(void *blob_pdev)
{
	struct pci_dev *real = wl_pci_dev_real(blob_pdev);

	if (real)
		pci_restore_state(real);
}

int wl_shim_pci_set_power_state(void *blob_pdev, int state)
{
	struct pci_dev *real = wl_pci_dev_real(blob_pdev);

	return real ? pci_set_power_state(real, state) : -ENODEV;
}

int wl_shim___pci_enable_wake(void *blob_pdev, int state, bool runtime, bool enable)
{
	struct pci_dev *real = wl_pci_dev_real(blob_pdev);

	return real ? pci_enable_wake(real, state, enable) : -ENODEV;
}

/* ---- printk --------------------------------------------------------- */

/* A macro over _printk() since 5.15. Last, so the pr_*() above still
 * expand to the real thing. */
#undef printk
int printk(const char *fmt, ...)
{
	va_list args;
	int r;

	va_start(args, fmt);
	r = vprintk(fmt, args);
	va_end(args);
	return r;
}
