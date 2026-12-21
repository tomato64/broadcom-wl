// SPDX-License-Identifier: GPL-2.0
/*
 * dhd.ko: the Broadcom symbols dhd.o expected FreshTomato's kernel to
 * provide.
 *
 * In FreshTomato these come from the kernel's `hnd` driver (siutils.c,
 * bcmsrom.c, hndfwd.c, linux_osl.c) and from the et/ctf/emf/igs modules.
 * linux_osl.c is compiled here for real (vendor/shared/); emf/igs/ctf are
 * the inert stubs shared with wl.ko (../wl_shadow_ctfstubs.c). That leaves:
 *
 *   getvar, si_getdevpathvar, dbushost_initvars_flash
 *       Build the radio's NVRAM, which dhd downloads into the dongle with
 *       the firmware. Rewritten here rather than compiled from siutils.c
 *       and bcmsrom.c, because those take dhd.o's si_t and would read its
 *       private si_info_t at whatever layout our flags give it. The only
 *       things needed from the si_t are the bus type (public, offset 4 of
 *       struct si_pub) and its osl handle, which dhd.o exports si_osh() for.
 *
 *   fwder_*
 *       FreshTomato's GMAC3 forwarder - the wired<->wireless bypass that
 *       talks to its et driver. Tomato64 runs mainline bgmac, so there is
 *       nothing to forward to. Every stub answers "no forwarder", which dhd.o
 *       already handles: ifp->fwdh stays NULL and the per-interface checks
 *       (dhd_sendup(): `if (ifp->fwdh) fwder_lookup(...)`) skip it.
 *
 *   osl_ctfpool_*, osl_pkt_frmfwder
 *       CTF packet pool and the forwarder's packet hand-off: only reached
 *       with CTF attached (ctf_attach_fn is NULL here) or from the
 *       forwarder (never bound).
 */

#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/string.h>

#include <typedefs.h>
#include <bcmdefs.h>
#include <osl.h>
#include <siutils.h>
#include <hndsoc.h>
#include <bcmutils.h>
#include <bcmnvram.h>

#include "dhd_shim.h"

/* ---- NVRAM ---------------------------------------------------------- */

/*
 * getvar(vars, name): look in a "name=value\0...\0\0" buffer first, then
 * NVRAM - FreshTomato's bcmutils.c semantics. dhd.o only ever passes NULL.
 */
char *getvar(char *vars, const char *name)
{
	char *s;
	int len;

	if (!name)
		return NULL;
	len = strlen(name);
	if (!len)
		return NULL;

	for (s = vars; s && *s;) {
		if (!memcmp(s, name, len) && s[len] == '=')
			return &s[len + 1];
		while (*s++)
			;
	}
	return nvram_get(name);
}

/*
 * What dhd.o needs from its own si_t: its bus type (public) and its osl
 * handle, through si_osh() - declared by <siutils.h>, defined by dhd.o.
 */

static bool wl_si_is_pci(si_t *sih)
{
	return BUSTYPE(sih->bustype) == PCI_BUS;
}

/* "pci/<bus>/<slot>/" - siutils.c's si_devpath() for the PCI case. */
static int wl_si_devpath(si_t *sih, char *path, int size)
{
	osl_t *osh = si_osh(sih);
	int n;

	if (!wl_si_is_pci(sih) || !osh)
		return -1;
	n = snprintf(path, size, "pci/%u/%u/", OSL_PCI_BUS(osh), OSL_PCI_SLOT(osh));
	return (n < 0 || n >= size) ? -1 : 0;
}

/* "pcie/<domain>/<bus>/" - si_devpath_pcie(). This is the form the
 * R8000's NVRAM uses (devpath0=pcie/1/1). */
static int wl_si_devpath_pcie(si_t *sih, char *path, int size)
{
	osl_t *osh = si_osh(sih);
	int n;

	if (!wl_si_is_pci(sih) || !osh)
		return -1;
	n = snprintf(path, size, "pcie/%u/%u/", OSL_PCIE_DOMAIN(osh), OSL_PCIE_BUS(osh));
	return (n < 0 || n >= size) ? -1 : 0;
}

/* Compare two devpaths, ignoring a trailing '/' on either. */
static bool wl_devpath_eq(const char *a, const char *b)
{
	size_t la = strlen(a), lb = strlen(b);

	if (la && a[la - 1] == '/')
		la--;
	if (lb && b[lb - 1] == '/')
		lb--;
	return la == lb && !memcmp(a, b, la);
}

/*
 * The "coded" prefix: devpath<N>=<this device's path> in NVRAM makes "<N>:"
 * the prefix for its variables. That is where the R8000 keeps its radio
 * calibration (0:pa5ga0=..., 1:rpcal2g=...). si_coded_devpathvar().
 */
static int wl_si_coded_prefix(si_t *sih, char *prefix, int size)
{
	char devpath[SI_DEVPATH_BUFSZ + 16], devpath_pcie[SI_DEVPATH_BUFSZ + 16];
	char name[24];
	bool have_pci, have_pcie;
	int idx;

	have_pci = !wl_si_devpath(sih, devpath, sizeof(devpath));
	have_pcie = !wl_si_devpath_pcie(sih, devpath_pcie, sizeof(devpath_pcie));
	if (!have_pci && !have_pcie)
		return -1;

	for (idx = 0; idx < SI_MAXCORES; idx++) {
		const char *p;

		snprintf(name, sizeof(name), "devpath%d", idx);
		p = getvar(NULL, name);
		if (!p)
			continue;
		if ((have_pci && wl_devpath_eq(p, devpath)) ||
		    (have_pcie && wl_devpath_eq(p, devpath_pcie))) {
			snprintf(prefix, size, "%d:", idx);
			return 0;
		}
	}
	return -1;
}

/* si_getdevpathvar(): <devpath>name, then <pcie devpath>name, then N:name. */
char *si_getdevpathvar(si_t *sih, const char *name)
{
	char var[SI_DEVPATH_BUFSZ + 48];
	char *val;
	int n;

	if (!wl_si_devpath(sih, var, sizeof(var))) {
		n = strlen(var);
		strscpy(var + n, name, sizeof(var) - n);
		if ((val = getvar(NULL, var)))
			return val;
	}
	if (!wl_si_devpath_pcie(sih, var, sizeof(var))) {
		n = strlen(var);
		strscpy(var + n, name, sizeof(var) - n);
		if ((val = getvar(NULL, var)))
			return val;
	}
	if (!wl_si_coded_prefix(sih, var, sizeof(var))) {
		n = strlen(var);
		strscpy(var + n, name, sizeof(var) - n);
		return getvar(NULL, var);
	}
	return NULL;
}

/*
 * dbushost_initvars_flash(sih, osh, &base, len): append every NVRAM
 * variable carrying this device's prefix to *base, prefix stripped, then a
 * terminating empty string; advance *base past it. bcmsrom.c's
 * initvars_flash(), which dhd_bus_download_firmware() calls after writing
 * wlunit= and boardrev= itself.
 */
#define WL_NVRAM_SPACE	0x10000

int dbushost_initvars_flash(si_t *sih, osl_t *osh, char **base, uint len)
{
	char devpath[SI_DEVPATH_BUFSZ + 16], devpath_pcie[SI_DEVPATH_BUFSZ + 16];
	char coded[16];
	int path_len = 0, pcie_len = 0, coded_len = 0;
	char *flash, *s, *vp = *base;
	int err = 0, nvars = 0;
	uint l, dl, copy_len;

	flash = kmalloc(WL_NVRAM_SPACE, GFP_KERNEL);
	if (!flash)
		return BCME_NOMEM;
	if (nvram_getall(flash, WL_NVRAM_SPACE)) {
		err = BCME_ERROR;
		goto out;
	}

	if (!wl_si_devpath(sih, devpath, sizeof(devpath)))
		path_len = strlen(devpath);
	if (!wl_si_devpath_pcie(sih, devpath_pcie, sizeof(devpath_pcie)))
		pcie_len = strlen(devpath_pcie);
	if (!wl_si_coded_prefix(sih, coded, sizeof(coded)))
		coded_len = strlen(coded);

	for (s = flash; *s; s += l + 1) {
		l = strlen(s);

		if (path_len && !strncmp(s, devpath, path_len))
			dl = path_len;
		else if (pcie_len && !strncmp(s, devpath_pcie, pcie_len))
			dl = pcie_len;
		else if (coded_len && !strncmp(s, coded, coded_len))
			dl = coded_len;
		else
			continue;

		copy_len = l - dl + 1;
		if (len < copy_len) {
			err = BCME_BUFTOOSHORT;
			goto out;
		}
		memcpy(vp, &s[dl], copy_len);
		vp += copy_len;
		len -= copy_len;
		nvars++;
	}

	if (len < 1) {
		err = BCME_BUFTOOSHORT;
		goto out;
	}
	*vp++ = '\0';
	*base = vp;

	pr_info("dhd: %d NVRAM variables for %s%s%s%s%s\n", nvars,
		path_len ? devpath : "", path_len ? " " : "",
		pcie_len ? devpath_pcie : "", coded_len ? " " : "",
		coded_len ? coded : "");
out:
	kfree(flash);
	return err;
}

/* ---- the GMAC3 forwarder: absent ------------------------------------ */

struct fwder;
struct net_device;
struct sk_buff;

/*
 * Must not return -1: dhd_attach() treats that as fatal. The unit indexes
 * dhd.o's own per-unit lock table, which init_module() sizes at 4.
 */
int fwder_assign(int mode, int radio_unit)
{
	return radio_unit & 3;
}

int fwder_affinity(int dir, int fwder_unit, int irq)
{
	return 0;
}

struct fwder *fwder_attach(int dir, int unit, int mode, void *bypass_fn,
			   struct net_device *dev, void *osh)
{
	return NULL;
}

struct fwder *fwder_dettach(struct fwder *fwder, int dir, int unit)
{
	return NULL;
}

int fwder_register(struct fwder *fwder, struct net_device *dev)
{
	return 0;
}

struct net_device *fwder_default(struct fwder *fwder)
{
	return NULL;
}

struct fwder *fwder_bind(struct fwder *mate, int unit, int subunit,
			 struct net_device *dev, bool attach)
{
	return NULL;
}

int fwder_reassoc(struct fwder *fwder, uint16 *symbol, unsigned int wofa)
{
	return 0;
}

int fwder_deassoc(struct fwder *fwder, uint16 *symbol, unsigned int wofa)
{
	return 0;
}

int fwder_flush(struct fwder *fwder, unsigned int wofa)
{
	return 0;
}

unsigned int fwder_lookup(struct fwder *fwder, uint16 *symbol, const int port)
{
	return ~0U;	/* FWDER_WOFA_INVALID */
}

int fwder_flood(struct fwder *fwder, struct sk_buff *skb, void *osh, bool clone,
		void *dev_start_xmit)
{
	return -1;	/* FWDER_FAILURE */
}

void fwder_fixup(struct fwder *fwder, struct sk_buff *skb)
{
}

void fwder_discard(struct fwder *fwder, struct sk_buff *skb)
{
}

/* ---- CTF packet pool and forwarder hand-off: never reached ---------- */

void *osl_ctfpool_add(osl_t *osh)
{
	return NULL;
}

void osl_ctfpool_replenish(osl_t *osh, uint thresh)
{
}

int32 osl_ctfpool_init(osl_t *osh, uint numobj, uint size)
{
	pr_err("dhd: osl_ctfpool_init() reached without CTF\n");
	return -1;
}

void osl_ctfpool_cleanup(osl_t *osh)
{
}

void *osl_pkt_frmfwder(osl_t *osh, void *skbs, int skb_cnt)
{
	pr_err_once("dhd: osl_pkt_frmfwder() reached with no forwarder\n");
	return NULL;
}
