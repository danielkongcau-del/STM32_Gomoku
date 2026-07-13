/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    usart.c
  * @brief   This file provides code for the configuration
  *          of the USART instances.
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

#include "usart.h"
#include <string.h>

UART_HandleTypeDef huart1;

uint8_t USART_RX_BUF[USART_REC_LEN];
volatile uint16_t USART_RX_STA = 0;

#define USART_LINE_QUEUE_DEPTH 8U

static uint8_t rx_byte;
static uint8_t rx_build_buf[USART_REC_LEN];
static uint16_t rx_build_len;
static char rx_line_queue[USART_LINE_QUEUE_DEPTH][USART_REC_LEN + 1U];
static volatile uint16_t rx_line_len[USART_LINE_QUEUE_DEPTH];
static volatile uint8_t rx_line_head;
static volatile uint8_t rx_line_tail;
static volatile uint8_t rx_line_count;

static void USART1_QueueLine(void);

void MX_USART1_UART_Init(void)
{
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;

  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
}

void USART1_StartReceive_IT(void)
{
  if (HAL_UART_Receive_IT(&huart1, &rx_byte, 1) != HAL_OK)
  {
    Error_Handler();
  }
}

void USART1_WriteString(const char *text)
{
  if (text == NULL)
  {
    return;
  }

  (void)HAL_UART_Transmit(&huart1,
                          (uint8_t *)text,
                          (uint16_t)strlen(text),
                          HAL_MAX_DELAY);
}

uint8_t USART1_ReadLine(char *line, uint16_t max_len)
{
  uint8_t tail;
  uint16_t len;
  uint16_t copy_len;

  if (line == NULL || max_len == 0U)
  {
    return 0U;
  }

  __disable_irq();
  if (rx_line_count == 0U)
  {
    __enable_irq();
    line[0] = '\0';
    return 0U;
  }

  tail = rx_line_tail;
  len = rx_line_len[tail];
  copy_len = len;
  if (copy_len >= max_len)
  {
    copy_len = max_len - 1U;
  }
  memcpy(line, rx_line_queue[tail], copy_len);
  line[copy_len] = '\0';

  rx_line_tail = (uint8_t)((tail + 1U) % USART_LINE_QUEUE_DEPTH);
  rx_line_count--;
  if (rx_line_count == 0U)
  {
    USART_RX_STA = 0U;
  }
  __enable_irq();

  return 1U;
}

void HAL_UART_MspInit(UART_HandleTypeDef *uartHandle)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  if (uartHandle->Instance == USART1)
  {
    PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_USART1;
    PeriphClkInit.Usart1ClockSelection = RCC_USART1CLKSOURCE_PCLK2;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
    {
      Error_Handler();
    }

    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    GPIO_InitStruct.Pin = GPIO_PIN_9 | GPIO_PIN_10;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    HAL_NVIC_SetPriority(USART1_IRQn, 3, 3);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
  }
}

void HAL_UART_MspDeInit(UART_HandleTypeDef *uartHandle)
{
  if (uartHandle->Instance == USART1)
  {
    __HAL_RCC_USART1_CLK_DISABLE();
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_9 | GPIO_PIN_10);
    HAL_NVIC_DisableIRQ(USART1_IRQn);
  }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    if (rx_byte == '\r' || rx_byte == '\n')
    {
      USART1_QueueLine();
    }
    else
    {
      if (rx_build_len < USART_REC_LEN)
      {
        rx_build_buf[rx_build_len] = rx_byte;
        USART_RX_BUF[rx_build_len] = rx_byte;
        rx_build_len++;
        USART_RX_STA = rx_build_len;
      }
      else
      {
        rx_build_len = 0U;
        USART_RX_STA = 0U;
      }
    }

    (void)HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    (void)HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
  }
}

int __io_putchar(int ch)
{
  uint8_t byte = (uint8_t)ch;
  HAL_UART_Transmit(&huart1, &byte, 1, HAL_MAX_DELAY);
  return ch;
}

static void USART1_QueueLine(void)
{
  uint16_t len = rx_build_len;
  uint8_t head;

  if (len == 0U)
  {
    return;
  }

  if (rx_line_count < USART_LINE_QUEUE_DEPTH)
  {
    head = rx_line_head;
    memcpy(rx_line_queue[head], rx_build_buf, len);
    rx_line_queue[head][len] = '\0';
    rx_line_len[head] = len;
    rx_line_head = (uint8_t)((head + 1U) % USART_LINE_QUEUE_DEPTH);
    rx_line_count++;
    USART_RX_STA = 0x8000U | len;
  }

  rx_build_len = 0U;
}
