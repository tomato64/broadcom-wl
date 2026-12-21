/*
 * The DHD host-side ioctl helpers wlconf_arm_7 calls.
 *
 * FreshTomato builds these into libshared (router/shared/wl.c) under
 * __CONFIG_DHDAP__. Tomato64's libshared is built once for every bcm53xx
 * board, so they live here instead and libshared stays as it is.
 *
 * wl_ioctl() is also defined here, and wins over libshared's for this
 * program (an executable's definition preempts a shared library's, also
 * for libshared's own wl_iovar_*() calls into it). dhd.ko reads a 28-byte
 * dhd_ioctl_t, one word longer than the 24-byte wl_ioctl_t libshared
 * fills in, and routes the call to the dongle or to the host driver by
 * that extra ->driver word. libshared leaves it as whatever was on the
 * stack; here it is always zero, i.e. "for the dongle".
 *
 * Copyright (C) 2014, Broadcom Corporation (dhd_* bodies, from FreshTomato
 * router/shared/wl.c). Same licence as wl.c.
 */

#include <typedefs.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <net/if.h>
#include <linux/sockios.h>

#include <bcmutils.h>
#include <wlioctl.h>
#include <dhdioctl.h>

int dhd_probe(char *name);
int dhd_ioctl(char *name, int cmd, void *buf, int len);
int dhd_iovar_setbuf(char *ifname, char *iovar, void *param, int paramlen,
		     void *bufptr, unsigned int buflen);
int dhd_iovar_setint(char *ifname, char *iovar, int val);
int dhd_bssiovar_setint(char *ifname, char *iovar, int bssidx, int val);
int wl_ioctl(char *name, int cmd, void *buf, int len);

static int devprivate(char *name, dhd_ioctl_t *ioc)
{
	struct ifreq ifr;
	int s, ret;

	if ((s = socket(AF_INET, SOCK_DGRAM, 0)) < 0) {
		perror("socket");
		return -1;
	}
	memset(&ifr, 0, sizeof(ifr));
	strncpy(ifr.ifr_name, name, IFNAMSIZ - 1);
	ifr.ifr_data = (caddr_t)ioc;
	ret = ioctl(s, SIOCDEVPRIVATE, &ifr);
	close(s);
	return ret;
}

int wl_ioctl(char *name, int cmd, void *buf, int len)
{
	dhd_ioctl_t ioc;
	char msg[100];
	int ret;

	memset(&ioc, 0, sizeof(ioc));
	ioc.cmd = cmd;
	ioc.buf = buf;
	ioc.len = len;

	if ((ret = devprivate(name, &ioc)) < 0 &&
	    cmd != WLC_GET_MAGIC && cmd != WLC_GET_BSSID) {
		if (cmd == WLC_GET_VAR || cmd == WLC_SET_VAR)
			snprintf(msg, sizeof(msg), "%s: WLC_%s_VAR(%s)", name,
				 cmd == WLC_GET_VAR ? "GET" : "SET", (char *)buf);
		else
			snprintf(msg, sizeof(msg), "%s: cmd=%d", name, cmd);
		perror(msg);
	}
	return ret;
}

int dhd_ioctl(char *name, int cmd, void *buf, int len)
{
	dhd_ioctl_t ioc;
	char msg[WLC_IOCTL_SMLEN];
	int ret;

	if (cmd == WLC_SET_VAR)
		cmd = DHD_SET_VAR;
	else if (cmd == WLC_GET_VAR)
		cmd = DHD_GET_VAR;

	memset(&ioc, 0, sizeof(ioc));
	ioc.cmd = cmd;
	ioc.buf = buf;
	ioc.len = len;
	ioc.driver = DHD_IOCTL_MAGIC;

	if ((ret = devprivate(name, &ioc)) < 0 && cmd != DHD_GET_MAGIC) {
		if (cmd == DHD_GET_VAR || cmd == DHD_SET_VAR)
			snprintf(msg, sizeof(msg), "%s: DHD_%s_VAR(%s)", name,
				 cmd == DHD_GET_VAR ? "GET" : "SET", (char *)buf);
		else
			snprintf(msg, sizeof(msg), "%s: dhd cmd=%d", name, cmd);
		perror(msg);
	}
	return ret;
}

/* 0 if <name> is driven by dhd, 1 otherwise (callers use !dhd_probe()). */
int dhd_probe(char *name)
{
	int val = 0;

	dhd_ioctl(name, DHD_GET_MAGIC, &val, sizeof(val));
	return val == DHD_IOCTL_MAGIC ? 0 : 1;
}

int dhd_iovar_setbuf(char *ifname, char *iovar, void *param, int paramlen,
		     void *bufptr, unsigned int buflen)
{
	size_t namelen;

	if (!iovar || !bufptr || paramlen < 0 || (paramlen > 0 && !param))
		return BCME_BADARG;
	namelen = strlen(iovar) + 1;
	if ((size_t)paramlen > buflen || namelen > buflen - (size_t)paramlen)
		return BCME_BUFTOOSHORT;

	memcpy(bufptr, iovar, namelen);
	if (paramlen)
		memcpy((char *)bufptr + namelen, param, paramlen);
	return dhd_ioctl(ifname, WLC_SET_VAR, bufptr, namelen + paramlen);
}

int dhd_iovar_setint(char *ifname, char *iovar, int val)
{
	char smbuf[WLC_IOCTL_SMLEN];

	return dhd_iovar_setbuf(ifname, iovar, &val, sizeof(val), smbuf, sizeof(smbuf));
}

/* "bsscfg:<iovar>\0" <bssidx> <val>, as libshared's wl_bssiovar_mkbuf(). */
int dhd_bssiovar_setint(char *ifname, char *iovar, int bssidx, int val)
{
	static const char prefix[] = "bsscfg:";
	char smbuf[WLC_IOCTL_SMLEN];
	size_t prefixlen = sizeof(prefix) - 1, namelen = strlen(iovar) + 1;
	size_t iolen = prefixlen + namelen + sizeof(int) + sizeof(int);
	char *p = smbuf;

	if (iolen > sizeof(smbuf))
		return BCME_BUFTOOSHORT;

	memcpy(p, prefix, prefixlen);
	p += prefixlen;
	memcpy(p, iovar, namelen);
	p += namelen;
	memcpy(p, &bssidx, sizeof(int));
	p += sizeof(int);
	memcpy(p, &val, sizeof(int));

	return dhd_ioctl(ifname, WLC_SET_VAR, smbuf, iolen);
}
