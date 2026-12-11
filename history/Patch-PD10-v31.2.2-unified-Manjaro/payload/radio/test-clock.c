#include <assert.h>
#include "../module/pd10-uart-rate.h"
int main(void){
 assert(pd10_uart_rate(0,0,0,0)==6500000UL);
 assert(pd10_uart_rate(2,0,0,0)==49250000UL);
 assert(pd10_uart_rate(2,8,0,0)==12312500UL);
 assert(pd10_uart_rate(2,16,0,0)==9850000UL);
 assert(pd10_uart_rate(2,24,0,0)==8208250UL);
 assert(pd10_uart_rate(1,8,0x0f10,0x10)==26000000UL);
}
