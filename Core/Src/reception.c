#include "reception.h"
#include "tim.h"

static volatile u8 RmtSta = 0;
static volatile u16 Dval = 0;
static volatile u32 RmtRec = 0;
volatile u8 RmtCnt = 0;

void Reception_Init(void)
{
  RmtSta = 0;
  RmtRec = 0;
  RmtCnt = 0;

  if (HAL_TIM_IC_Start_IT(&htim3, TIM_CHANNEL_4) != HAL_OK)
  {
    Error_Handler();
  }
  __HAL_TIM_ENABLE_IT(&htim3, TIM_IT_UPDATE);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM3)
  {
    if ((RmtSta & 0x80U) != 0U)
    {
      RmtSta &= (u8)~0x10U;

      if ((RmtSta & 0x0FU) == 0x00U)
      {
        RmtSta |= (1U << 6);
      }

      if ((RmtSta & 0x0FU) < 14U)
      {
        RmtSta++;
      }
      else
      {
        RmtSta &= (u8)~(1U << 7);
        RmtSta &= 0xF0U;
      }
    }
  }
}

void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance != TIM3)
  {
    return;
  }

  if (RDATA == GPIO_PIN_SET)
  {
    TIM_RESET_CAPTUREPOLARITY(&htim3, TIM_CHANNEL_4);
    TIM_SET_CAPTUREPOLARITY(&htim3, TIM_CHANNEL_4, TIM_ICPOLARITY_FALLING);
    __HAL_TIM_SET_COUNTER(&htim3, 0);
    RmtSta |= 0x10U;
  }
  else
  {
    Dval = (u16)HAL_TIM_ReadCapturedValue(&htim3, TIM_CHANNEL_4);
    TIM_RESET_CAPTUREPOLARITY(&htim3, TIM_CHANNEL_4);
    TIM_SET_CAPTUREPOLARITY(&htim3, TIM_CHANNEL_4, TIM_ICPOLARITY_RISING);

    if ((RmtSta & 0x10U) != 0U)
    {
      if ((RmtSta & 0x80U) != 0U)
      {
        if (Dval > 200U && Dval < 900U)
        {
          RmtRec <<= 1;
        }
        else if (Dval > 1200U && Dval < 2000U)
        {
          RmtRec <<= 1;
          RmtRec |= 1U;
        }
        else if (Dval > 2000U && Dval < 3000U)
        {
          RmtCnt++;
          RmtSta &= 0xF0U;
        }
      }
      else if (Dval > 4000U && Dval < 5000U)
      {
        RmtSta |= (1U << 7);
        RmtCnt = 0;
      }
    }

    RmtSta &= (u8)~(1U << 4);
  }
}

u8 Remote_Scan(void)
{
  u8 sta = 0;
  u8 t1;
  u8 t2;
  u32 rec;

  if ((RmtSta & (1U << 6)) != 0U)
  {
    rec = RmtRec;
    t1 = (u8)(rec >> 24);
    t2 = (u8)((rec >> 16) & 0xFFU);

    if ((t1 == (u8)~t2) && (t1 == REMOTE_ID))
    {
      t1 = (u8)(rec >> 8);
      t2 = (u8)rec;

      if (t1 == (u8)~t2)
      {
        sta = t1;
      }
    }

    if ((sta == 0U) || ((RmtSta & 0x80U) == 0U))
    {
      RmtSta &= (u8)~(1U << 6);
      RmtCnt = 0;
    }
  }

  return sta;
}
