/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    usart.h
  * @brief   This file contains all the function prototypes for
  *          the usart.c file.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __USART_H__
#define __USART_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

#define USART_REC_LEN 200U

extern UART_HandleTypeDef huart1;
extern uint8_t USART_RX_BUF[USART_REC_LEN];
extern volatile uint16_t USART_RX_STA;

void MX_USART1_UART_Init(void);
void USART1_StartReceive_IT(void);
uint8_t USART1_ReadLine(char *line, uint16_t max_len);
void USART1_WriteString(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* __USART_H__ */
