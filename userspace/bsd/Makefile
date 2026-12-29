# Broadcom's band steering daemon (Basic > Network > Wireless Band Steering).
#
# Moves clients between the 2.4 and 5 GHz radio when both use the same SSID.
# It hears the driver's association and probe events from eapd over UDP on
# loopback (eapd's bsd_eap.c) and polls the radios with the driver's private
# ioctls. rc starts it only when smart_connect_x is set.
#
# Source is FreshTomato's router/bsd/. For wl.ko boards with two radios
# (R7000, R6400); rc never starts it on the dhd.ko ones (R8000, R7900), whose
# ioctl structs and three-radio policy FreshTomato builds separately.
#
# Four source changes. Casts in four log messages: time_t is 64-bit on musl, and
# passing it for %lu shifts every argument after it, so a later %s dereferences
# garbage and debug output (bsd_msglevel) would crash the daemon. The
# built-in fallback policy names wl0/wl1, as rc's defaults do. And bsd_5g_only
# is defined once, in bsd_main.c: a definition in bsd.h does not link with
# GCC 10 and later (-fno-common). And the main loop times its own poll interval:
# musl's select() does not write the remaining time back, so it never polled.

include ../common.mk

# TOMATO_ARM is FreshTomato's: dual-band setup instead of a boardtype lookup,
# and uptime() from libshared.
CFLAGS_ALL  = $(BCM_CPPFLAGS) -DTOMATO_ARM -Isrc -I$(USERSPACE)/nas/src $(BCM_CFLAGS)

OBJS := src/bsd_main.o src/bsd.o src/bsd_engine.o src/bsd_util.o \
	src/bsd_comm.o src/bsd_default.o

# Compiled in rather than linked from libshared, which does not export them.
OBJS += bcmutils.o bcmwifi_channels.o

# Ours, not Broadcom's: turns a bare "Segmentation fault" into a pc and a fault
# address. The target has no gdb, strace or core dumps.
OBJS += crashinfo.o

all: bsd

bsd: $(OBJS)
	$(CC) $(CFLAGS_ALL) $(BCM_LDFLAGS) -o $@ $^ -lnvram -lshared

%.o: %.c
	$(CC) $(CFLAGS_ALL) -c -o $@ $<

bcmutils.o: $(VENDOR)/shared/bcmutils.c
	$(CC) $(CFLAGS_ALL) -c -o $@ $<

bcmwifi_channels.o: $(VENDOR)/shared/bcmwifi/src/bcmwifi_channels.c
	$(CC) $(CFLAGS_ALL) -c -o $@ $<

crashinfo.o: $(USERSPACE)/crashinfo.c
	$(CC) $(CFLAGS_ALL) -c -o $@ $<

clean:
	rm -f $(OBJS) bsd
