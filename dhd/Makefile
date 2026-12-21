# dhd.ko: everything except the kernel module build itself, which kbuild
# runs from dhd/Kbuild. Called from ../Makefile before kbuild runs.
#
#   1. objcopy FreshTomato's dhd.o into dhd_blob.o_shipped, rerouting each
#      kernel import whose ABI changed since 2.6.36 to its shim;
#   2. copy the shadow layer shared with wl.ko into common/, so it compiles
#      against THIS module's 2.6.36 offsets (dhd.o's sk_buff is not
#      wl_apsta.o's - see shadow/dhdflags) and include path.

OBJCOPY ?= objcopy

SHARED_SRC := wl_shadow_skb.c wl_shadow_netdev.c wl_shadow_pci.c \
	      wl_shadow_timer.c wl_shadow_tasklet.c wl_shadow_l2c.c \
	      wl_shadow_nvram.c wl_shadow_ctfstubs.c
SHARED_HDR := wl_shadow.h wl_shadow_skb.h wl_shadow_netdev.h wl_shadow_pci.h \
	      wl_blob_ctx.h

.PHONY: all clean
all: dhd_blob.o_shipped $(addprefix common/,$(SHARED_SRC) $(SHARED_HDR))

common/%: ../%
	@mkdir -p common
	cp -p $< $@

# Interposition, as in ../Makefile: --redefine-sym rewrites only the blob's
# references, leaving the real kernel functions callable from the shims.
#
# __param goes for the same reason it went from wl.ko: 2.6.36's struct
# kernel_param is 16 bytes, 6.12's 20, and the loader would walk the array
# with the wrong stride. dhd_shim_main.c re-exposes the parameters rc uses.
# instance_base is static in the blob (module_param made it so) and is
# globalized so the shim can set it.
REROUTE := \
	init_module=dhd_blob_init_module cleanup_module=dhd_blob_cleanup_module \
	init_timer_key=wl_shim_init_timer_key mod_timer=wl_shim_mod_timer \
	del_timer_sync=wl_shim_del_timer_sync \
	skb_push=wl_shim_skb_push skb_pull=wl_shim_skb_pull \
	netif_rx=wl_shim_netif_rx netif_rx_ni=wl_shim_netif_rx_ni \
	eth_type_trans=wl_shim_eth_type_trans dev_kfree_skb_any=wl_shim_dev_kfree_skb_any \
	alloc_etherdev_mq=wl_shim_alloc_etherdev_mq \
	register_netdev=wl_shim_register_netdev register_netdevice=wl_shim_register_netdevice \
	unregister_netdev=wl_shim_unregister_netdev \
	unregister_netdevice_queue=wl_shim_unregister_netdevice_queue \
	free_netdev=wl_shim_free_netdev __netif_schedule=wl_shim___netif_schedule \
	__pci_register_driver=wl_shim___pci_register_driver \
	pci_unregister_driver=wl_shim_pci_unregister_driver \
	pci_enable_device=wl_shim_pci_enable_device pci_disable_device=wl_shim_pci_disable_device \
	pci_set_master=wl_shim_pci_set_master pci_save_state=wl_shim_pci_save_state \
	pci_restore_state=wl_shim_pci_restore_state pci_set_power_state=wl_shim_pci_set_power_state \
	__pci_enable_wake=wl_shim___pci_enable_wake \
	outer_cache=wl_shim_outer_cache \
	tasklet_init=wl_shim_tasklet_init __tasklet_schedule=wl_shim___tasklet_schedule \
	tasklet_kill=wl_shim_tasklet_kill \
	_raw_spin_lock_bh=wl_shim__raw_spin_lock_bh _raw_spin_unlock_bh=wl_shim__raw_spin_unlock_bh \
	schedule_timeout=wl_shim_schedule_timeout sched_setscheduler=wl_shim_sched_setscheduler \
	__init_waitqueue_head=wl_shim___init_waitqueue_head \
	add_wait_queue=wl_shim_add_wait_queue remove_wait_queue=wl_shim_remove_wait_queue \
	prepare_to_wait=wl_shim_prepare_to_wait finish_wait=wl_shim_finish_wait \
	__wake_up=wl_shim___wake_up \
	down=wl_shim_down down_interruptible=wl_shim_down_interruptible up=wl_shim_up \
	complete=wl_shim_complete wait_for_completion=wl_shim_wait_for_completion \
	complete_and_exit=wl_shim_complete_and_exit \
	kthread_create=wl_shim_kthread_create daemonize=wl_shim_daemonize \
	allow_signal=wl_shim_allow_signal \
	__kmalloc=wl_shim___kmalloc kmem_cache_alloc=wl_shim_kmem_cache_alloc \
	kmalloc_caches=wl_shim_kmalloc_caches \
	msecs_to_jiffies=wl_shim_msecs_to_jiffies cancel_work_sync=wl_shim_cancel_work_sync \
	request_threaded_irq=wl_shim_request_threaded_irq free_irq=wl_shim_free_irq \
	register_inet6addr_notifier=wl_shim_register_inet6addr_notifier \
	unregister_inet6addr_notifier=wl_shim_unregister_inet6addr_notifier \
	register_reboot_notifier=wl_shim_register_reboot_notifier \
	unregister_reboot_notifier=wl_shim_unregister_reboot_notifier \
	bus_find_device=wl_shim_bus_find_device \
	platform_driver_register=wl_shim_platform_driver_register \
	platform_driver_unregister=wl_shim_platform_driver_unregister \
	platform_get_resource_byname=wl_shim_platform_get_resource_byname \
	filp_open=wl_shim_filp_open filp_close=wl_shim_filp_close kernel_read=wl_shim_kernel_read

# Depends on Makefile: editing the list must rebuild the shipped object, or a
# stale one keeps the old names and the reroute silently does nothing.
dhd_blob.o_shipped: vendor/dhd/dhd.o Makefile
	$(OBJCOPY) $(foreach r,$(REROUTE),--redefine-sym $(r)) \
	  --remove-section __param --remove-section .rel__param \
	  --globalize-symbol instance_base \
	  $< $@

clean:
	rm -rf dhd_blob.o_shipped common
