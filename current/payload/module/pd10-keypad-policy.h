/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_KEYPAD_POLICY_H
#define PD10_KEYPAD_POLICY_H
/* MT6575 vendor kpd.c: four 16-bit banks and eight bits in bank 4,
 * active-low. Board-specific key assignments are supplied by DT. */
#define PD10_KPD_BANKS 5
#define PD10_KPD_KEYS 72
static inline unsigned int pd10_kpd_mask(unsigned int bank)
{ return bank < 4 ? 0xffffU : bank == 4 ? 0xffU : 0U; }
static inline unsigned int pd10_kpd_pressed(unsigned int sample,unsigned int bit)
{ return !(sample & (1U << bit)); }
/* Stock MT6329 bank0 CHRSTATUS (0x09), PWRKEY_DEB bit 3, 0=pressed. */
static inline unsigned int pd10_powerkey_pressed(unsigned int status)
{ return !(status & (1U << 3)); }
/* Kernel-level POWER hold watchdog: 5s triggers orderly_poweroff(true) even
 * if userspace/UI is frozen; 8s forces kernel_power_off(). Armed only after
 * observing a released state so a held power key at boot never loops. */
#define PD10_POWERKEY_ORDERLY_MS 5000ULL
#define PD10_POWERKEY_FORCE_MS   8000ULL
enum pd10_pwrkey_hold_action {
 PD10_PWRKEY_HOLD_NONE = 0,
 PD10_PWRKEY_HOLD_ORDERLY_OFF = 1,
 PD10_PWRKEY_HOLD_FORCE_OFF = 2,
};
struct pd10_pwrkey_hold {
 unsigned int armed;
 unsigned int active;
 unsigned int stage;
 unsigned long long pressed_ms;
};
static inline enum pd10_pwrkey_hold_action
pd10_pwrkey_hold_update(struct pd10_pwrkey_hold *h, unsigned int pressed,
                        unsigned long long now_ms)
{
 if (!pressed) {
  h->armed = 1U;
  h->active = 0U;
  h->stage = 0U;
  h->pressed_ms = 0ULL;
  return PD10_PWRKEY_HOLD_NONE;
 }
 if (!h->armed)
  return PD10_PWRKEY_HOLD_NONE;
 if (!h->active) {
  h->active = 1U;
  h->stage = 0U;
  h->pressed_ms = now_ms;
  return PD10_PWRKEY_HOLD_NONE;
 }
 if (now_ms < h->pressed_ms)
  return PD10_PWRKEY_HOLD_NONE;
 if (h->stage < 1U && now_ms - h->pressed_ms >= PD10_POWERKEY_ORDERLY_MS) {
  h->stage = 1U;
  return PD10_PWRKEY_HOLD_ORDERLY_OFF;
 }
 if (h->stage < 2U && now_ms - h->pressed_ms >= PD10_POWERKEY_FORCE_MS) {
  h->stage = 2U;
  return PD10_PWRKEY_HOLD_FORCE_OFF;
 }
 return PD10_PWRKEY_HOLD_NONE;
}
#endif
