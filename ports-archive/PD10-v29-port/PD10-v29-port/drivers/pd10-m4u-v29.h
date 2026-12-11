/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_M4U_V29_H
#define PD10_M4U_V29_H
#include <linux/device.h>
#include <linux/types.h>
int pd10_m4u_map(struct device *,unsigned int,u64,dma_addr_t,size_t);
int pd10_m4u_unmap(struct device *,unsigned int,u64,size_t);
int pd10_m4u_port(struct device *,unsigned int,unsigned int,bool);
#endif
