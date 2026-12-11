/* clock.h —— 系统时钟与延时 */
#ifndef _CLOCK_H
#define _CLOCK_H

#include <stdint.h>

extern volatile uint32_t SystemCoreClock;

void clock_init_48m(void);
void delay_ms(uint32_t ms);

#endif
