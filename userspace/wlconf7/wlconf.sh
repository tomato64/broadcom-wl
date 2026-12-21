#!/bin/sh
# /usr/sbin/wlconf: one bcm53xx image drives two driver generations.
#   dhd.ko (R8000/R7900, BCM43602 full dongle, SDK7 firmware) -> wlconf7
#   wl.ko  (R7000 and the other BCM4360 boards, SDK6)          -> wlconf6
# rc loads exactly one of them per board (rc/bcm53xx_board.c).
[ -d /sys/module/dhd ] && exec /usr/sbin/wlconf7 "$@"
exec /usr/sbin/wlconf6 "$@"
