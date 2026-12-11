/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_UART_RATE_H
#define PD10_UART_RATE_H
/* MT6575 vendor mt6575_get_bus_freq() and uart.c use bus_khz*1000/4.
 * Read PLL and divider only: never reprogram the system bus to set a baud. */
static inline unsigned long pd10_uart_rate(unsigned int mux,unsigned int div,unsigned int con0,unsigned int con1)
{
 unsigned long khz; unsigned int fb,pre,post,sel=(mux&3),d=(div>>3)&3;
 if(sel==0)khz=26000;
 else if(sel==2)khz=197000;
 else{
  fb=(con0>>4)&3;pre=(con0>>6)&3;post=(con1>>4)&3;
  khz=26000UL*(((con0>>8)&127)+1)*(fb==0?1:fb==1?2:4)/(pre==0?1:pre==1?2:4)/(post==0?1:post==1?2:4);
 }
 if(d)khz/=d==1?4:d==2?5:6;
 return khz*250UL;
}
#endif
