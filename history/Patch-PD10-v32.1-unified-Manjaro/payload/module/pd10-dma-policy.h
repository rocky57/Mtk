/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_DMA_POLICY_H
#define PD10_DMA_POLICY_H
/* MT6575 basic DMA, not descriptor DMA; original controller size is 16 bits.
 * Keep identification, short HIF registers, odd lengths and EXT_CSD in PIO. */
static inline int pd10_dma_eligible(unsigned int op,unsigned int n,int sdio)
{
 return n>=256 && n<=16384 && !(n&3) && (sdio?op==53:(((op==17||op==24)&&n==512)||((op==18||op==25)&&n>=1024&&!(n&511))));
}
static inline unsigned int pd10_dma_ctrl(unsigned int n)
{
 /* LASTBUF, conservative burst encoding zero, basic mode. */
 return (n<<16)|(1U<<10);
}
#endif
