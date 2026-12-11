#include "../drivers/pd10-afe-dl1.h"
int pd10_afe_compile_test(void __iomem *afe, u64 dma, u32 bytes);
int pd10_afe_compile_test(void __iomem *afe, u64 dma, u32 bytes)
{
 return pd10_afe_dl1_set_buffer(afe, dma, bytes);
}
