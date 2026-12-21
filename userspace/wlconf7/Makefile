# wlconf for the SDK7 full-dongle radios (dhd.ko: R8000/R7900 BCM43602).
#
# Source is FreshTomato's router/wlconf_arm_7/, which FreshTomato builds for
# its src-rt-7.x.main targets with -D__CONFIG_DHDAP__. It differs from the
# SDK6 wlconf in ../wlconf where the dongle needs it: WLC_UP/WLC_DOWN with a
# zero length (dhd rejects a NULL buffer with a length as BCME_BADADDR), the
# DHD-only iovars (ampdu_mpdu, wet, psta, wmf_*) sent through dhd's own ioctl
# path, and the 7.x wlioctl structures the 43602 firmware (7.10.274.33) speaks.
#
# Built against the SDK7 headers carried for dhd.ko (dhd/vendor/include) ahead
# of libshared's SDK6 ones. Installed as /usr/sbin/wlconf7; /usr/sbin/wlconf is
# a dispatcher that runs it when dhd.ko is the loaded driver.

include ../common.mk

DHDVENDOR := $(CURDIR)/../../dhd/vendor

# Replace common.mk's SDK6 include order: SDK7 wlioctl/typedefs/proto first.
CFLAGS_ALL  = -std=gnu11 -Iinclude -Isrc
CFLAGS_ALL += -I$(DHDVENDOR)/include -I$(DHDVENDOR)/common-include
CFLAGS_ALL += -I$(LIBSHARED)
CFLAGS_ALL += -DWLCONF7_NO_DPSTA -D__CONFIG_DHDAP__ -D__CONFIG_TOAD__ -DMFP -D__CONFIG_MFP__
CFLAGS_ALL += -DBCMWPA2 -DBCMQOS -DEXT_ACS -DD11AC_IOTYPES
CFLAGS_ALL += $(CPPFLAGS) $(BCM_CFLAGS)

OBJS := src/wlconf.o src/bcmwifi_channels.o src/dhd_ioctl.o

all: wlconf7

wlconf7: $(OBJS)
	$(CC) $(CFLAGS_ALL) $(BCM_LDFLAGS) -o $@ $^ -lnvram -lshared

%.o: %.c
	$(CC) $(CFLAGS_ALL) -c -o $@ $<

clean:
	rm -f $(OBJS) wlconf7
