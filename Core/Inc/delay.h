#ifndef __ATK_COMPAT_DELAY_H__
#define __ATK_COMPAT_DELAY_H__

#include "main.h"
#include "sys.h"

void delay_init(u8 sysclk);
void delay_ms(u32 nms);
void delay_us(u32 nus);

#endif /* __ATK_COMPAT_DELAY_H__ */
