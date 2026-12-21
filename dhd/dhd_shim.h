/* SPDX-License-Identifier: GPL-2.0 */
/*
 * dhd.ko: prototypes for the objcopy reroute targets that live in dhd/.
 * The shared ones (skb, netdev, pci, timer, tasklet) are in ../wl_shadow.h.
 *
 * Blob-visible pointers to objects laid out for 2.6.36 are void * on
 * purpose, as in ../wl_shadow.h: they are not the 6.12 types.
 */
#ifndef DHD_SHIM_H
#define DHD_SHIM_H

#include <linux/types.h>
#include <linux/interrupt.h>

struct wait_queue_entry;
struct lock_class_key;
struct notifier_block;
struct bus_type;
struct device;
struct task_struct;
struct work_struct;

/* dhd_shim_ti.c */
void wl_shim__raw_spin_lock_bh(raw_spinlock_t *lock);
void wl_shim__raw_spin_unlock_bh(raw_spinlock_t *lock);
signed long wl_shim_schedule_timeout(signed long timeout);
int  wl_shim_sched_setscheduler(void *task, int policy, const void *param);
void wl_shim___init_waitqueue_head(void *q, struct lock_class_key *key);
void wl_shim_add_wait_queue(void *q, struct wait_queue_entry *wq);
void wl_shim_remove_wait_queue(void *q, struct wait_queue_entry *wq);
void wl_shim_prepare_to_wait(void *q, struct wait_queue_entry *wq, int state);
void wl_shim_finish_wait(void *q, struct wait_queue_entry *wq);
void wl_shim___wake_up(void *q, unsigned int mode, int nr, void *key);
void wl_shim_down(void *sem);
int  wl_shim_down_interruptible(void *sem);
void wl_shim_up(void *sem);
void wl_shim_complete(void *x);
void wl_shim_wait_for_completion(void *x);
void __noreturn wl_shim_complete_and_exit(void *x, long code);
struct task_struct *wl_shim_kthread_create(int (*fn)(void *), void *data,
					   const char namefmt[], ...);
void wl_shim_daemonize(const char *name, ...);
int  wl_shim_allow_signal(int sig);

/* dhd_shim_kernel.c */
void *wl_shim___kmalloc(size_t size, unsigned int flags236);
void *wl_shim_kmem_cache_alloc(void *cachep, unsigned int flags236);
extern u8 wl_shim_kmalloc_caches[];
unsigned long wl_shim_msecs_to_jiffies(const unsigned int m);
bool wl_shim_cancel_work_sync(struct work_struct *work);
void wl_shim_work_exit(void);
int  wl_shim_request_threaded_irq(unsigned int irq, irq_handler_t handler,
				  irq_handler_t thread_fn, unsigned long flags236,
				  const char *name, void *dev);
void wl_shim_free_irq(unsigned int irq, void *dev);
int  wl_shim_register_inet6addr_notifier(struct notifier_block *nb);
int  wl_shim_unregister_inet6addr_notifier(struct notifier_block *nb);
int  wl_shim_register_reboot_notifier(struct notifier_block *nb);
int  wl_shim_unregister_reboot_notifier(struct notifier_block *nb);
struct device *wl_shim_bus_find_device(const struct bus_type *bus, struct device *start,
				       void *data, void *match);
int  wl_shim_platform_driver_register(void *drv);
void wl_shim_platform_driver_unregister(void *drv);
void *wl_shim_platform_get_resource_byname(void *pdev, unsigned int type, const char *name);
void *wl_shim_filp_open(const char *name, int flags, umode_t mode);
int  wl_shim_filp_close(void *f, void *id);
int  wl_shim_kernel_read(void *f, loff_t off, char *buf, unsigned long count);
void *wl_shim_alloc_etherdev_mq(int sizeof_priv, unsigned int queue_count);
int  wl_shim_netif_rx_ni(void *blob_skb);
void wl_shim_dev_kfree_skb_any(void *blob_skb);
int  wl_shim_pci_save_state(void *blob_pdev);
void wl_shim_pci_restore_state(void *blob_pdev);
int  wl_shim_pci_set_power_state(void *blob_pdev, int state);
int  wl_shim___pci_enable_wake(void *blob_pdev, int state, bool runtime, bool enable);

/* The blob's own module entry, renamed out of the way by objcopy. */
int  dhd_blob_init_module(void);
void dhd_blob_cleanup_module(void);

#endif /* DHD_SHIM_H */
