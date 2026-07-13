#ifndef __BUZZER_H__
#define __BUZZER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

void Buzzer_Init(void);
void Buzzer_Task(void);
void Buzzer_PlayHumanMove(void);
void Buzzer_PlayAiMove(void);
void Buzzer_Stop(void);

#ifdef __cplusplus
}
#endif

#endif /* __BUZZER_H__ */
