/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_MT6620_WAKEUP_H
#define PD10_MT6620_WAKEUP_H
#include <linux/device.h>
#include <linux/pm_wakeup.h>
#include <linux/kernel.h>
#include <linux/errno.h>

/* CONFIG_ANDROID in mainline enables Binder, not the Android 3.x
 * wakelock API. Preserve the vendor timer/IRQ wake policy using the
 * mainline wakeup-source API. Do not enable suspend on an unported board.
 */
typedef struct pd10_wake_lock {
    struct wakeup_source *ws;
} KAL_WAKE_LOCK_T, *P_KAL_WAKE_LOCK_T;

static inline int pd10_wake_lock_init(P_KAL_WAKE_LOCK_T lock, const char *name)
{
    lock->ws = wakeup_source_register(NULL, name);
    if (IS_ENABLED(CONFIG_PM_SLEEP) && !lock->ws) {
        pr_err("PD10 MT6620: cannot register wakeup source %s\n", name);
        return -ENOMEM;
    }
    /* Mainline has no suspend to block when PM_SLEEP is disabled. */
    return 0;
}
static inline void pd10_wake_lock_destroy(P_KAL_WAKE_LOCK_T lock)
{
    if (lock->ws) {
        wakeup_source_unregister(lock->ws);
        lock->ws = NULL;
    }
}
static inline void pd10_wake_lock_hold(P_KAL_WAKE_LOCK_T lock)
{
    if (lock->ws)
        __pm_stay_awake(lock->ws);
}
static inline void pd10_wake_lock_timeout(P_KAL_WAKE_LOCK_T lock, unsigned int ms)
{
    /* The vendor KAL_HZ is fixed at 1000, independent of CONFIG_HZ. */
    if (lock->ws)
        __pm_wakeup_event(lock->ws, max_t(unsigned int, 1, ms));
}
static inline void pd10_wake_unlock(P_KAL_WAKE_LOCK_T lock)
{
    if (lock->ws)
        __pm_relax(lock->ws);
}
#define KAL_WAKE_LOCK_INIT(adapter, lock, name) pd10_wake_lock_init(lock, name)
#define KAL_WAKE_LOCK_DESTROY(adapter, lock) pd10_wake_lock_destroy(lock)
#define KAL_WAKE_LOCK(adapter, lock) pd10_wake_lock_hold(lock)
#define KAL_WAKE_LOCK_TIMEOUT(adapter, lock, ms) pd10_wake_lock_timeout(lock, ms)
#define KAL_WAKE_UNLOCK(adapter, lock) pd10_wake_unlock(lock)
#endif
