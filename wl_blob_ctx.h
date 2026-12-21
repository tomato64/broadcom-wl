/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Entry/exit bracket for every call from the kernel into a blob.
 *
 * wl.ko does not need it, so for that module both macros compile to nothing
 * and nothing about the R7000 build changes.
 *
 * dhd.ko does (built with -DWL_SHADOW_FAKE_TI). dhd.o open-codes 2.6.36's
 * `current`, in_interrupt() and access_ok() as loads from a thread_info at
 * the bottom of the 8K stack - `sp & ~8191`, then +4 preempt_count, +8
 * addr_limit, +12 task. 6.12 ARM keeps thread_info inside task_struct
 * (THREAD_INFO_IN_TASK), so there is nothing there but raw stack. Each entry
 * point therefore writes a 2.6.36 thread_info prefix into those three words
 * of whatever stack it is running on, pointing ->task at a 2.6.36
 * task_struct prefix kept in the bracket's own frame, and puts the old words
 * back on the way out. Word 0 (->flags) is left alone on purpose: it holds
 * STACK_END_MAGIC, CONFIG_SCHED_STACK_END_CHECK is on, and the blob is not
 * known to read it. See dhd/dhd_shim_ti.c.
 *
 * The bracket nests: a hard interrupt taken while softirq-context blob code
 * is running lands on the same IRQ stack, saves the softirq's words and
 * restores them, so each level sees its own context.
 */
#ifndef WL_BLOB_CTX_H
#define WL_BLOB_CTX_H

#ifdef WL_SHADOW_FAKE_TI

#include <linux/types.h>

/* The 2.6.36 task_struct prefix the blob may touch: ->state at 0 (written by
 * its inline set_current_state()) and ->lock_depth at 20 (read by its inline
 * in_atomic()). 16 words is generous; only those two are live. */
#define WL236_FAKE_TASK_WORDS	16

struct wl_blob_ctx {
	unsigned long	*base;		/* stack base the words were written at */
	unsigned long	saved[3];	/* the stack's own words 1..3 */
	u32		task[WL236_FAKE_TASK_WORDS];
	u32		magic;
};

void wl_blob_enter(struct wl_blob_ctx *ctx);
void wl_blob_exit(struct wl_blob_ctx *ctx);

/* WL_BLOB_DECL goes with the declarations, the other two around the call. */
#define WL_BLOB_DECL	struct wl_blob_ctx __wl_blob_ctx;
#define WL_BLOB_ENTER()	wl_blob_enter(&__wl_blob_ctx)
#define WL_BLOB_EXIT()	wl_blob_exit(&__wl_blob_ctx)

#else

#define WL_BLOB_DECL
#define WL_BLOB_ENTER()	do { } while (0)
#define WL_BLOB_EXIT()	do { } while (0)

#endif /* WL_SHADOW_FAKE_TI */

#endif /* WL_BLOB_CTX_H */
