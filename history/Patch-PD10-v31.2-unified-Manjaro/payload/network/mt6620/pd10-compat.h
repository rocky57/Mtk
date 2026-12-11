/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_MT6620_COMPAT_H
#define PD10_MT6620_COMPAT_H
#include <linux/version.h>
#include <linux/kernel.h>
#include <linux/atomic.h>
#include <linux/etherdevice.h>
#include <linux/firmware.h>
#include <linux/fs.h>
#include <linux/mmc/sdio_func.h>
#include <linux/sched/signal.h>
#include <linux/sched/task.h>
#include <linux/slab.h>
#include <linux/timer.h>
#include <linux/uaccess.h>
#include <net/cfg80211.h>
#define IEEE80211_BAND_2GHZ NL80211_BAND_2GHZ
#define IEEE80211_BAND_5GHZ NL80211_BAND_5GHZ
#define IEEE80211_BAND_NUM NUM_NL80211_BANDS
#define PD10_IDLE 0
#define PD10_CONNECTING 1
#define PD10_CONNECTED 2
static inline void pd10_scan_done(struct cfg80211_scan_request *request, bool aborted)
{
    struct cfg80211_scan_info info = { .aborted = aborted };
    cfg80211_scan_done(request, &info);
}
#endif
