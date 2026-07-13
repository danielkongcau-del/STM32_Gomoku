#ifndef __RECEPTION_H
#define __RECEPTION_H

#include "sys.h"

#define RDATA                 HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_1)
#define REMOTE_ID             0U

#define IR_KEY_POWER          162U
#define IR_KEY_UP             98U
#define IR_KEY_PLAY           2U
#define IR_KEY_ALIENTEK       226U
#define IR_KEY_RIGHT          194U
#define IR_KEY_LEFT           34U
#define IR_KEY_VOL_MINUS      224U
#define IR_KEY_DOWN           168U
#define IR_KEY_VOL_PLUS       144U
#define IR_KEY_1              104U
#define IR_KEY_2              152U
#define IR_KEY_3              176U
#define IR_KEY_4              48U
#define IR_KEY_5              24U
#define IR_KEY_6              122U
#define IR_KEY_7              16U
#define IR_KEY_8              56U
#define IR_KEY_9              90U
#define IR_KEY_0              66U
#define IR_KEY_DELETE         82U

extern volatile u8 RmtCnt;

void Reception_Init(void);
u8 Remote_Scan(void);

#endif
