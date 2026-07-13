#include "delay.h"

void delay_init(u8 sysclk)
{
  (void)sysclk;
}

void delay_ms(u32 nms)
{
  HAL_Delay(nms);
}

void delay_us(u32 nus)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t cycles = (HAL_RCC_GetHCLKFreq() / 1000000U) * nus;

  if ((CoreDebug->DEMCR & CoreDebug_DEMCR_TRCENA_Msk) == 0U)
  {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    start = DWT->CYCCNT;
  }

  while ((DWT->CYCCNT - start) < cycles)
  {
  }
}
