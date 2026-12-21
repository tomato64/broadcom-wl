// SPDX-License-Identifier: GPL-2.0
/*
 * dhd.ko: everything that depends on "the current task" or on a 2.6.36
 * scheduling primitive laid out inline in the blob.
 *
 * Three different problems, all found in dhd.o's disassembly:
 *
 * 1. The blob open-codes current_thread_info() as `sp & ~8191` and then loads
 *    +4 (preempt_count, for in_interrupt()/in_atomic()), +8 (addr_limit, for
 *    access_ok()) and +12 (task, for `current`). On 6.12 ARM thread_info
 *    lives in task_struct, so those words are raw stack. wl_blob_enter()
 *    fills them in for the duration of each call into the blob; see
 *    ../wl_blob_ctx.h. The task pointer leads to a 2.6.36 task_struct
 *    prefix: ->state (offset 0), which the blob's inline
 *    set_current_state() writes and schedule_timeout() below honours, and
 *    ->lock_depth (offset 20), which its inline in_atomic() reads and must
 *    say -1, "no BKL".
 *
 *    The fake task is never handed to the kernel: every import that takes
 *    a task pointer or stores `current` somewhere the kernel reads it
 *    (sched_setscheduler, wait queue entries) is rerouted here and given
 *    the real one.
 *
 * 2. FreshTomato's 2.6.36 spinlock_t is 8 bytes (lock + break_lock, from
 *    CONFIG_GENERIC_LOCKBREAK); 6.12's is 4. So every struct that embeds one
 *    and is initialised inline - wait_queue_head_t, struct semaphore,
 *    struct completion - has its later fields 4 bytes further along than
 *    the kernel expects. Probed (shadow/offsets-2.6.36.h):
 *
 *                       2.6.36 (blob)            6.12
 *      semaphore        lock 0-7, count 8, list 12 | lock 0, count 4, list 8
 *      wait_queue_head  lock 0-7, list 8          | lock 0, head 4
 *      completion       done 0, wait 4 (16 bytes) | done 0, swait 4 (12)
 *
 *    The fix is one pointer adjustment. Handing the kernel (blob + 4) for a
 *    semaphore or wait queue head makes its lock word the blob's
 *    break_lock (initialised 0 inline, never used by the blob) and every
 *    field after it line up exactly. A completion's embedded wait queue is
 *    adjusted the same way when the blob initialises it, so (blob + 4)
 *    works for the completion as a whole: its ->done is then that
 *    break_lock word, which is also 0, and the blob never reads ->done
 *    itself. static_asserts below pin the 6.12 side.
 *
 * 3. kthread_create() was a real variadic function in 2.6.36 and is a
 *    macro now; daemonize() is gone; complete_and_exit() became
 *    kthread_complete_and_exit(); sched_setscheduler() is no longer
 *    exported to modules at all.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/sched/task_stack.h>
#include <linux/kthread.h>
#include <linux/slab.h>
#include <linux/wait.h>
#include <linux/semaphore.h>
#include <linux/completion.h>
#include <linux/swait.h>
#include <linux/build_bug.h>
#include <uapi/linux/sched/types.h>

#include "shadow/offsets-2.6.36.h"
#include "wl_blob_ctx.h"
#include "dhd_shim.h"

/* ---- the layout facts this file stands on --------------------------- */

static_assert(THREAD_SIZE == WL236_THREAD_SIZE,
	      "the blob masks sp with 8191; the stack base must be where it looks");
static_assert(WL236_THREAD_INFO_PREEMPT_COUNT == 4 &&
	      WL236_THREAD_INFO_ADDR_LIMIT == 8 &&
	      WL236_THREAD_INFO_TASK == 12,
	      "wl_blob_enter() writes words 1..3 of the stack base");
static_assert(WL236_TASK_STRUCT_STATE == 0 && WL236_TASK_STRUCT_LOCK_DEPTH == 20,
	      "fake task layout");

static_assert(sizeof(spinlock_t) == 4,
	      "the +4 adjustment assumes a 4-byte 6.12 lock (no lock debugging)");
static_assert(sizeof(struct semaphore) == 16 &&
	      offsetof(struct semaphore, count) == 4 &&
	      offsetof(struct semaphore, wait_list) == 8,
	      "6.12 semaphore layout");
static_assert(WL236_SEMAPHORE_COUNT == 8 && WL236_SEMAPHORE_WAIT_LIST == 12,
	      "2.6.36 semaphore layout");
static_assert(sizeof(struct wait_queue_head) == 12 &&
	      offsetof(struct wait_queue_head, head) == 4,
	      "6.12 wait_queue_head layout");
static_assert(WL236_WAIT_QUEUE_HEAD_T_TASK_LIST == 8,
	      "2.6.36 wait_queue_head layout");
static_assert(sizeof(struct completion) == 16 &&
	      offsetof(struct completion, wait) == 4 &&
	      offsetof(struct swait_queue_head, task_list) == 4,
	      "6.12 completion layout");
static_assert(WL236_COMPLETION_WAIT == 4, "2.6.36 completion layout");
static_assert(offsetof(struct wait_queue_entry, private) == WL236_WAIT_QUEUE_T_PRIVATE &&
	      offsetof(struct wait_queue_entry, func) == WL236_WAIT_QUEUE_T_FUNC &&
	      offsetof(struct wait_queue_entry, entry) == WL236_WAIT_QUEUE_T_TASK_LIST &&
	      sizeof(struct wait_queue_entry) == WL236_WAIT_QUEUE_T_SIZEOF,
	      "wait queue entries are used in place, so must match exactly");
static_assert(TASK_INTERRUPTIBLE == WL236_TASK_INTERRUPTIBLE &&
	      TASK_UNINTERRUPTIBLE == WL236_TASK_UNINTERRUPTIBLE,
	      "task state values");

#define WL_BLOB_CTX_MAGIC	0x5731544Bu	/* "W1TK" */

/* The +4 view: what the kernel is handed for a blob-laid-out object. */
#define K(p)	((void *)((u8 *)(p) + 4))

/* ---- 1. the fake thread_info --------------------------------------- */

static inline unsigned long *wl_stack_base(void)
{
	return (unsigned long *)(current_stack_pointer & ~(THREAD_SIZE - 1));
}

void wl_blob_enter(struct wl_blob_ctx *ctx)
{
	unsigned long *base = wl_stack_base();

	ctx->base = base;
	ctx->saved[0] = base[1];
	ctx->saved[1] = base[2];
	ctx->saved[2] = base[3];

	memset(ctx->task, 0, sizeof(ctx->task));
	ctx->task[WL236_TASK_STRUCT_LOCK_DEPTH / 4] = (u32)-1;
	ctx->magic = WL_BLOB_CTX_MAGIC;

	/*
	 * preempt_count: the blob tests 0x01ffff00 (2.6.36's hardirq+softirq
	 * mask) and, for in_atomic(), the whole word against lock_depth. 6.12
	 * ARM has the same softirq and hardirq bit positions, so the real count
	 * reads correctly. A snapshot: it is right for the context the blob
	 * was entered in, which is what each of its checks asks about.
	 */
	base[1] = preempt_count();
	base[2] = TASK_SIZE;		/* 2.6.36 USER_DS */
	base[3] = (unsigned long)ctx->task;
}

void wl_blob_exit(struct wl_blob_ctx *ctx)
{
	unsigned long *base = ctx->base;

	base[1] = ctx->saved[0];
	base[2] = ctx->saved[1];
	base[3] = ctx->saved[2];
	ctx->magic = 0;
}

/*
 * The fake task the blob is using right now, or NULL if this stack has none
 * (the blob was entered by some path that is not bracketed - which would be
 * a bug in this port, and is reported once).
 */
static u32 *wl_current_fake_task(void)
{
	unsigned long *base = wl_stack_base();
	u32 *task = (u32 *)base[3];
	struct wl_blob_ctx *ctx;

	if ((unsigned long)task < (unsigned long)base ||
	    (unsigned long)task >= (unsigned long)base + THREAD_SIZE)
		goto none;
	ctx = container_of((u32 (*)[WL236_FAKE_TASK_WORDS])task,
			   struct wl_blob_ctx, task);
	if (ctx->magic != WL_BLOB_CTX_MAGIC)
		goto none;
	return task;
none:
	pr_warn_once("dhd: blob running on an unbracketed stack (%px); "
		     "its view of current is garbage\n", base);
	return NULL;
}

/* ---- bh spinlocks ---------------------------------------------------- */

/*
 * wl_blob_enter() snapshots preempt_count into the fake thread_info, but the
 * blob changes it while it runs: its perimeter lock is a spin_lock_bh()
 * held across dhd_bus_start(), and dhd_timeout_expired() asks the fake word
 * whether it is atomic - busy-wait with osl_delay() if so, sleep in
 * schedule_timeout() if not. With a stale 0 it slept under the lock
 * ("scheduling while atomic", 0x400), the scheduler's BUG path reset the
 * softirq count, and the unlocks that followed drove it negative - first
 * hardware load, 2026-12-19. So every bh lock/unlock refreshes the word.
 * (PREEMPT_NONE: plain and irqsave spinlocks do not touch preempt_count,
 * and the blob reads irqs-disabled from CPSR itself.)
 */
static void wl_blob_refresh_preempt(void)
{
	unsigned long *base = wl_stack_base();
	u32 *task = (u32 *)base[3];

	if ((unsigned long)task >= (unsigned long)base &&
	    (unsigned long)task < (unsigned long)base + THREAD_SIZE &&
	    container_of((u32 (*)[WL236_FAKE_TASK_WORDS])task,
			 struct wl_blob_ctx, task)->magic == WL_BLOB_CTX_MAGIC)
		base[1] = preempt_count();
}

void wl_shim__raw_spin_lock_bh(raw_spinlock_t *lock)
{
	_raw_spin_lock_bh(lock);
	wl_blob_refresh_preempt();
}

void wl_shim__raw_spin_unlock_bh(raw_spinlock_t *lock)
{
	_raw_spin_unlock_bh(lock);
	wl_blob_refresh_preempt();
}

/* ---- scheduling ----------------------------------------------------- */

/*
 * 2.6.36: set_current_state(TASK_INTERRUPTIBLE); schedule_timeout(t) - with
 * the first half inlined into the blob as a store to current->state, i.e.
 * into the fake task. Move it onto the real task here, or schedule_timeout()
 * returns at once and the blob's wait loops spin.
 *
 * prepare_to_wait() callers set the real state through the kernel and leave
 * the fake one at 0, so only a non-zero fake state is applied.
 */
signed long wl_shim_schedule_timeout(signed long timeout)
{
	u32 *task = wl_current_fake_task();

	if (task && task[0])
		set_current_state(task[0] & (TASK_INTERRUPTIBLE | TASK_UNINTERRUPTIBLE));
	return schedule_timeout(timeout);
}

/*
 * 2.6.36 sched_setscheduler(task, policy, param). Only ever called by the
 * blob's setScheduler() for its own threads, with `current` - the fake one.
 * Not exported in 6.12; the sanctioned module interface is sched_set_fifo(),
 * which also picks the priority (FreshTomato asked for 99).
 */
int wl_shim_sched_setscheduler(void *task, int policy, const void *param)
{
	if (policy == SCHED_FIFO || policy == SCHED_RR)
		sched_set_fifo(current);
	else
		sched_set_normal(current, 0);
	return 0;
}

/* ---- wait queues ---------------------------------------------------- */

/*
 * 2.6.36: void __init_waitqueue_head(wait_queue_head_t *q,
 *                                    struct lock_class_key *key)
 * 6.12 added a name in between - and the head itself is 4 bytes skewed.
 */
void wl_shim___init_waitqueue_head(void *q, struct lock_class_key *key)
{
	/*
	 * The blob's own lock word, which the kernel never sees, is zeroed
	 * too: for the wait queue inside a struct completion it is what the
	 * kernel's view reads as ->done, and 2.6.36's init_completion() left
	 * its initialisation to this very call.
	 */
	*(u32 *)q = 0;
	__init_waitqueue_head(K(q), "dhd", key);
}

/*
 * The entry is the blob's (on its stack), laid out exactly as 6.12's - only
 * ->private is wrong: DEFINE_WAIT/DECLARE_WAITQUEUE stored the fake current
 * there, and the wake function hands ->private to try_to_wake_up().
 */
static void wl_fix_wait_entry(struct wait_queue_entry *wq)
{
	if (wq->private != (void *)current)
		wq->private = current;
}

void wl_shim_add_wait_queue(void *q, struct wait_queue_entry *wq)
{
	wl_fix_wait_entry(wq);
	add_wait_queue(K(q), wq);
}

void wl_shim_remove_wait_queue(void *q, struct wait_queue_entry *wq)
{
	remove_wait_queue(K(q), wq);
}

void wl_shim_prepare_to_wait(void *q, struct wait_queue_entry *wq, int state)
{
	wl_fix_wait_entry(wq);
	prepare_to_wait(K(q), wq, state);
}

void wl_shim_finish_wait(void *q, struct wait_queue_entry *wq)
{
	finish_wait(K(q), wq);
}

/* 2.6.36: void __wake_up(wait_queue_head_t *, unsigned int mode,
 *                        int nr_exclusive, void *key) */
void wl_shim___wake_up(void *q, unsigned int mode, int nr, void *key)
{
	__wake_up(K(q), mode, nr, key);
}

/* ---- semaphores ----------------------------------------------------- */

void wl_shim_down(void *sem)
{
	down(K(sem));
}

int wl_shim_down_interruptible(void *sem)
{
	return down_interruptible(K(sem));
}

void wl_shim_up(void *sem)
{
	up(K(sem));
}

/* ---- completions ---------------------------------------------------- */

void wl_shim_complete(void *x)
{
	complete(K(x));
}

void wl_shim_wait_for_completion(void *x)
{
	wait_for_completion(K(x));
}

/*
 * Removed in 5.17. Only the blob's own kthreads call it, as their last act -
 * which is exactly kthread_complete_and_exit()'s contract.
 */
void __noreturn wl_shim_complete_and_exit(void *x, long code)
{
	kthread_complete_and_exit(K(x), code);
}

/* ---- kernel threads ------------------------------------------------- */

struct wl_kthread_start {
	int	(*fn)(void *);
	void	*data;
};

/*
 * Runs the blob's thread function with a fake thread_info that lives as long
 * as the thread does. The bracket is never closed: the blob's threads end in
 * complete_and_exit(), which does not return.
 */
static int wl_kthread_tramp(void *arg)
{
	struct wl_kthread_start start = *(struct wl_kthread_start *)arg;
	int ret;
	WL_BLOB_DECL

	kfree(arg);
	WL_BLOB_ENTER();
	ret = start.fn(start.data);
	WL_BLOB_EXIT();
	return ret;
}

/*
 * 2.6.36: struct task_struct *kthread_create(int (*fn)(void *), void *data,
 *                                           const char namefmt[], ...)
 * Returns the real task; the blob only wake_up_process()es it and keeps the
 * pointer, both fine.
 */
struct task_struct *wl_shim_kthread_create(int (*fn)(void *), void *data,
					   const char namefmt[], ...)
{
	struct wl_kthread_start *start;
	struct task_struct *t;
	char name[TASK_COMM_LEN];
	va_list args;

	va_start(args, namefmt);
	vsnprintf(name, sizeof(name), namefmt, args);
	va_end(args);

	start = kmalloc(sizeof(*start), GFP_KERNEL);
	if (!start)
		return ERR_PTR(-ENOMEM);
	start->fn = fn;
	start->data = data;

	t = kthread_create(wl_kthread_tramp, start, "%s", name);
	if (IS_ERR(t))
		kfree(start);
	return t;
}

/* Gone since 3.8; a kthread already is everything daemonize() made it. */
void wl_shim_daemonize(const char *name, ...)
{
}

/* A static inline over kernel_sigaction() in 6.12. */
int wl_shim_allow_signal(int sig)
{
	kernel_sigaction(sig, SIG_KTHREAD);
	return 0;
}
