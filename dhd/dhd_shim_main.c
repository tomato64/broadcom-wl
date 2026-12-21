// SPDX-License-Identifier: GPL-2.0
/*
 * dhd.ko: module entry, and the module parameters dhd.o lost.
 *
 * dhd.o is FreshTomato's prebuilt Broadcom DHD 1.194.33 (built 2023-01-12
 * against Linux 2.6.36.4), the host side of the BCM43602 full-dongle radios
 * on the Netgear R8000/R7900. Its firmware (43602a1 7.10.274.33) is built
 * into it and downloaded at probe. Unlike wl_apsta.o it is GPL - its
 * .modinfo says "GPL v2" - so nothing here has to relicense it.
 *
 * Its __param section is dropped by the Makefile (2.6.36 layout; see
 * ../Makefile on why wl.ko had to do the same), so the parameters
 * FreshTomato's rc passes are re-exposed here and written into the blob's
 * globals before its init runs.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/string.h>

#include "wl_blob_ctx.h"
#include "wl_shadow.h"
#include "wl_shadow_pci.h"
#include "wl_shadow_netdev.h"
#include "dhd_shim.h"
#include "dhd_wet.h"

/* ---- the blob's globals --------------------------------------------- */

extern char iface_name[16];	/* "wl" -> wl0, wl1, ... in probe order */
extern int  instance_base;	/* --globalize-symbol'd: module_param made it static */
extern int  dhd_msg_level;

static char ifname[16];
module_param_string(iface_name, ifname, sizeof(ifname), 0);
MODULE_PARM_DESC(iface_name, "interface name prefix, e.g. wl; empty means eth%d");

static int instbase;
module_param_named(instance_base, instbase, int, 0);
MODULE_PARM_DESC(instance_base, "first wl unit number (FreshTomato passes 0)");

/*
 * Writable at run time too: /sys/module/dhd/parameters/dhd_msg_level goes
 * straight into the blob's own dhd_msg_level.
 */
static int msglevel = 0x1;		/* DHD_ERROR_VAL */

static int msglevel_set(const char *val, const struct kernel_param *kp)
{
	int err = param_set_int(val, kp);

	if (!err)
		dhd_msg_level = msglevel;
	return err;
}

static const struct kernel_param_ops msglevel_ops = {
	.set = msglevel_set,
	.get = param_get_int,
};
module_param_cb(dhd_msg_level, &msglevel_ops, &msglevel, 0644);
MODULE_PARM_DESC(dhd_msg_level, "dhd_msg_level: 1=errors, 2=trace, 4=info, 8=data");

/* ---- our own knobs -------------------------------------------------- */

/*
 * FreshTomato numbers Northstar PCIe domains from 1, mainline from 0; the
 * NVRAM devpaths (devpath0=pcie/1/1 ...) follow FreshTomato. Same knob as
 * wl.ko's, see ../wl_shadow_debug.c.
 */
int wl_pci_domain_offset = 1;
module_param_named(pcidomain_offset, wl_pci_domain_offset, int, 0644);
MODULE_PARM_DESC(pcidomain_offset,
		 "added to the PCI domain when building the NVRAM devpath (default 1)");

/* Shared skb code: frames to dump at netif_rx(). See ../wl_shadow_skb.c. */
int wl_rx_trace;
module_param_named(rx_trace, wl_rx_trace, int, 0644);
MODULE_PARM_DESC(rx_trace, "number of received frames to log (0 = off)");

/* Declared by ../wl_shadow.h for wl.ko's hnddma.c; nothing reads it here. */
int wl_dma_trace;

/* ---- entry ---------------------------------------------------------- */

static int __init dhd_shim_init(void)
{
	int err;
	WL_BLOB_DECL

	err = wl_shadow_skb_init();
	if (err)
		return err;
	wl_shadow_l2c_init();	/* outer_cache: the blob's si/ai code syncs L2 */
	err = wl_shadow_netdev_notifier_init();	/* interface renames */
	if (err) {
		wl_shadow_skb_exit();
		return err;
	}

	if (ifname[0])
		strscpy(iface_name, ifname, sizeof(iface_name));
	instance_base = instbase;
	dhd_msg_level = msglevel;

	pr_info("dhd: shim init (iface_name='%s', instance_base=%d, msglevel=0x%x, "
		"pcidomain_offset=%d)\n", iface_name[0] ? iface_name : "(eth%d)",
		instance_base, dhd_msg_level, wl_pci_domain_offset);

	WL_BLOB_ENTER();
	err = dhd_blob_init_module();
	WL_BLOB_EXIT();
	if (err) {
		wl_shadow_netdev_notifier_exit();
		wl_shadow_skb_exit();
		return err;
	}
	return 0;
}

static void __exit dhd_shim_exit(void)
{
	WL_BLOB_DECL

	WL_BLOB_ENTER();
	dhd_blob_cleanup_module();
	WL_BLOB_EXIT();
	wl_shadow_netdev_notifier_exit();

	wl_shadow_timer_exit();
	wl_shadow_tasklet_exit();
	wl_shim_work_exit();
	wl_shadow_skb_exit();
	wl_shadow_netdev_exit();
	dhd_wet_exit();
	wl_shadow_nvram_exit();
	wl_shadow_pci_exit();
}

module_init(dhd_shim_init);
module_exit(dhd_shim_exit);

/*
 * The blob's .modinfo already says "GPL v2" and modpost reads it from there;
 * stating it again for the shim's own objects is harmless and keeps it true
 * if the blob is ever swapped.
 */
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Broadcom DHD (FreshTomato SDK7 dhd.o) on a 2.6.36 shadow layer");
