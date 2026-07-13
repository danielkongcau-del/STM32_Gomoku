#ifndef __GOMOKU_H__
#define __GOMOKU_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

void Gomoku_Init(void);
void Gomoku_Task(void);
void Gomoku_OnButtonEdge(uint16_t gpio_pin);

#ifdef __cplusplus
}
#endif

#endif /* __GOMOKU_H__ */
