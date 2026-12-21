# dhd/ — dhd.ko, for the Netgear R8000 and R7900

The R8000's three radios are BCM43602s run as **full dongles**: the 802.11
stack runs in firmware on the radio, and the host driver is Broadcom's DHD
(Dongle Host Driver), not `wl`. FreshTomato builds the R8000 from
`src-rt-7.x.main` with `NOWL=y` and loads `dhd.ko`; on a running FreshTomato
R8000, `lsmod` shows `dhd`, `et`, `emf`, `igs` and no `wl`.

`dhd.ko` here is FreshTomato's prebuilt `dhd.o` linked against the shadow
layer `wl.ko` already uses, extended for what DHD does differently.

**Status (2026-12-19): written and compile-checked only.** Every object
compiles cleanly with clang against a 6.12.112 bcm53xx tree. Every
undefined symbol in the rerouted blob resolves to a shim or a 6.12 export,
and nothing is defined twice. It has not been linked by the real toolchain
or loaded on hardware.

## The blob

| | |
|---|---|
| source | FreshTomato `src-rt-6.x.4708/router/dhd/linux/2023/dhd.o` (md5 `e95e82f8…`) |
| version | DHD 1.194.33 (r526004), built 2023-01-12, GCC 4.5.3 |
| firmware | 43602a1 `pcie-ag-splitrx-fdap-mbss-mfp-wl11k-wl11u-txbf-pktctx-amsdutx-ampduretry-chkd2hdma-proptxstatus` 7.10.274.33, built into `.init.data` |
| licence | `.modinfo`: **GPL v2**. Unlike `wl_apsta.o`, no relicensing step is needed |
| imports | 179 symbols, against `wl_apsta.o`'s 259 |

Most of the SoC/PCIe backplane code (`si_*`, `ai_*`, `pktq_*`, `bcm_*`) is
inside the blob. What it imports is the OSL (compiled here, from
`vendor/shared/linux_osl.c`), plus kernel APIs.

## What is different from wl.ko

**Its own 2.6.36 layout.** `dhd.o` was built against src-rt-7.x.main's
kernel headers with a different flag set. Its `sk_buff` has `pktc_cb`,
`ctf_pppoe_cb`, `ctfmap` and no BCMFA fields, so `->cb` is at 48, not 40,
and `->dev` is at 44, not 36. `len`, `data` and `protocol` are where wl.ko
has them, which is exactly the kind of coincidence that would have hidden
the difference. The flags in `shadow/dhdflags` were chosen so the probe
reproduces what the disassembly shows: `pktc_flags` at 108
(`dhd_rx_frame`: `ldr [skb,#0x6c]; ands #8` = PKTISCHAINED), `protocol` at
142, `data` at 188, `len` at 120. `shadow/mkoffsets236.sh` regenerates
`shadow/offsets-2.6.36.h`. It uses clang's ARM target, so no cross toolchain
is needed, and it reproduces wl.ko's `../shadow/offsets-2.6.36.h` exactly
when given the 6.x tree and `../shadow/wlflags`.

**The shared shadow sources are compiled twice.** `Makefile` copies them into
`common/`, so they build against this module's offsets. Everything in them
that dhd needs and wl does not is under `#ifdef WL_SHADOW_DHD` or
`WL_SHADOW_FAKE_TI`. wl.ko's objects were checked function by function
against the pre-change tree: only relocation addresses moved.

**`current`, open-coded.** The blob computes `current_thread_info()` as
`sp & ~8191` and loads +4 (preempt_count), +8 (addr_limit) and +12 (task).
6.12 ARM has `THREAD_INFO_IN_TASK`, so those words are raw stack. Every
entry into the blob therefore goes through `WL_BLOB_ENTER/EXIT`
(`../wl_blob_ctx.h`, `dhd_shim_ti.c`). The bracket writes a 2.6.36
thread_info prefix and a fake task (`->state`, `->lock_depth = -1`) for the
duration of the call, then restores the stack's own words. Word 0 is never
touched: it is `STACK_END_MAGIC`, and `CONFIG_SCHED_STACK_END_CHECK=y`. The
entries covered are:

- netdev ops and ethtool,
- PCI probe, remove and shutdown,
- timers, tasklets, the ISR, the work item and the kthreads,
- module init and exit.

Every import that takes a task, or stores `current` where the kernel reads
it, is given the real one: `sched_setscheduler`, wait-queue entries, and
`schedule_timeout` (which applies the fake `->state` the blob wrote).

**8-byte spinlocks.** FreshTomato's 2.6.36 `spinlock_t` is 8 bytes
(GENERIC_LOCKBREAK), so its semaphores, wait-queue heads and completions all
have their later fields 4 bytes further on than 6.12's. Handing the kernel
`blob + 4` lines every field up. The 6.12 lock word then lands on the
blob's unused `break_lock`. `static_assert`s pin both sides.

**Other reroutes.**

- `kmalloc_caches`, the 2.6.36 array of structs, is replaced by an array of
  the same shape, so the blob's pointer identifies the size class.
- GFP flags are reinterpreted.
- `request_threaded_irq` is bracketed.
- `schedule_work` gets the 0x300 `->data` fix and a bracketed trampoline.
- `dev_{get,set}_drvdata` work on the pci_dev shadow.
- `dev->destructor` is honoured: dhd never frees an unregistered netdev
  itself. The shim uses `needs_free_netdev` and `priv_destructor` instead.
- `->reg_state` is mirrored.
- The pci_dev shadow carries every BAR (dhd maps BAR2, the dongle TCM) and a
  `bus` with `->number`.

**No forwarder, no CTF, no platform device.**

- The `fwder_*` stubs answer "no GMAC3 forwarder". dhd already handles that
  case: `ifp->fwdh` stays NULL.
- `ctf_attach_fn` is NULL.
- `bus_find_device` answers "none", which sends `dhd_wifi_platform_register_drv()`
  straight to `dhd_bus_register()`, the same path FreshTomato takes.
- The inet6addr and reboot notifiers are not registered.
- File-based firmware loading is refused: the firmware is built in.

**NVRAM for the dongle.** `dhd_bus_download_firmware()` builds the radio's
NVRAM from `wlunit=`, `boardrev=`, and every host variable with this
device's prefix. `dhd_shim_bcm.c` reimplements `si_getdevpathvar()` and
`dbushost_initvars_flash()` to do this, using only dhd's exported
`si_osh()` and the public `si_pub.bustype`. The R8000 keys its radios
`devpath0=pcie/1/1`, `devpath1=pcie/2/3` and `devpath2=pcie/2/4`, and keeps
the calibration under `0:`, `1:` and `2:`. Mainline numbers those PCIe
domains 0 and 1, hence `pcidomain_offset=1`, as for wl.ko.

**Coherence.** FreshTomato hands the dongle's rings plain `kmalloc` memory
and relies on the Cortex-A9 ACP. Mainline sets no ACP up, so here
`osl_dma_alloc_consistent()` is `dma_alloc_coherent()`, and
`osl_acp_war_enab()` and `osl_arch_is_coherent()` return 0.
`osl_cache_flush()` and `osl_cache_inv()` sync against the real device and
skip anything outside the linear map.

## Parameters

| parameter | default | |
|---|---|---|
| `iface_name` | (empty = `eth%d`) | rc passes `wl`, giving wl0, wl1, wl2 in PCI probe order |
| `instance_base` | 0 | first wl unit |
| `dhd_msg_level` | 1 | DHD_ERROR; 0x2 trace, 0x4 info, 0x100 PCIe |
| `pcidomain_offset` | 1 | added to the PCI domain for NVRAM devpaths |
| `rx_trace` | 0 | dump N received frames at netif_rx() |

## First hardware run: what to look for

1. `insmod dhd.ko iface_name=wl instance_base=0 dhd_msg_level=0x101` with the
   UART attached.
2. `dhd: shim init` is printed, then three `dhdpcie_pci_probe` lines and
   `dhd: N NVRAM variables for pci/... pcie/... 0:`. N should be around
   104, 76 and 104, matching the counts on FreshTomato.
3. "dongle image array download" must not fail, and the firmware version
   line (7.10.274.33) must appear.
4. `ip link` shows wl0..wl2, and `wl -i wlN band` tells which is which.
   `rc/rc/bcm53xx_board.c` in tomato64 assumes wl0 = 5 GHz high,
   wl1 = 2.4 GHz and wl2 = 5 GHz low.

## Known gaps / TODO

- **OPEN: Media Bridge (`psta`) does not work. Next step: run it on
  FreshTomato and compare.** Status as of 2026-12-20 (broadcom-wl `61ba148`,
  R8000 against a BE14000 test AP):
  - AP, client (open and WPA2) and wireless ethernet bridge (`wet`, done on
    the host in `dhd_wet.c`) all work.
  - In `psta` the dongle does create a proxy STA per LAN MAC, and dhd
    registers them through the shim (`wl1.1`, `wl1.2`, ...), but none ever
    associates: the AP's hostapd, at full debug, sees no authentication
    from those MACs. The dongle deletes and recreates each proxy about
    every 3.5 s and prints nothing about why.
  - FreshTomato's `hotplug_net()` only brings psta interfaces up and sends
    `eapd` a dif event; nothing obviously missing on our side for an open
    network.
  - To do: flash FreshTomato on the R8000, set up Media Bridge to an open
    AP, and check whether it works there at all with this same dhd.o and
    43602 firmware. If it does, compare what it sends the dongle (wlconf
    iovars, dhd iovars, events) with what Tomato64 sends. If it does not,
    treat it as a firmware limitation and point users at `wet`.
- **Userspace:** `wlconf` is SDK7 (`userspace/wlconf7`, chosen by the
  `/usr/sbin/wlconf` script when dhd.ko is loaded); `nas` and `eapd` are
  still the SDK6 builds and work for WPA2 AP and client.
- The firmware lives in `.init.data`, which is freed after module init. A
  firmware reload after init (dongle trap recovery) would read freed
  memory. FreshTomato has the same property.
- FreshTomato's kernel runs a PEX8603 setup at boot ("Setting PEX8603 UpPort
  to 0dB de-emphasis"). Mainline does not. Watch for link errors on the two
  radios behind the switch.
- The 6.12 lock-layout `static_assert`s assume no spinlock debugging.
