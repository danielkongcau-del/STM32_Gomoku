#include "buzzer.h"

#define BUZZER_PORT       GPIOB
#define BUZZER_PIN        GPIO_PIN_2
#define BUZZER_ON_LEVEL   GPIO_PIN_SET
#define BUZZER_OFF_LEVEL  GPIO_PIN_RESET

typedef struct
{
  uint16_t duration_ms;
  GPIO_PinState level;
} BuzzerStep;

static const BuzzerStep human_move_pattern[] =
{
  {40U, BUZZER_ON_LEVEL},
  {1U, BUZZER_OFF_LEVEL}
};

static const BuzzerStep ai_move_pattern[] =
{
  {55U, BUZZER_ON_LEVEL},
  {85U, BUZZER_OFF_LEVEL},
  {55U, BUZZER_ON_LEVEL},
  {1U, BUZZER_OFF_LEVEL}
};

static const BuzzerStep *active_pattern;
static uint8_t active_length;
static uint8_t active_index;
static uint32_t step_start_tick;

static void Buzzer_Write(GPIO_PinState level);
static void Buzzer_Start(const BuzzerStep *pattern, uint8_t length);
static void Buzzer_ApplyStep(const BuzzerStep *step);

void Buzzer_Init(void)
{
  active_pattern = NULL;
  active_length = 0U;
  active_index = 0U;
  step_start_tick = 0U;
  Buzzer_Write(BUZZER_OFF_LEVEL);
}

void Buzzer_Task(void)
{
  uint32_t now;

  if (active_pattern == NULL)
  {
    return;
  }

  now = HAL_GetTick();
  if ((now - step_start_tick) < active_pattern[active_index].duration_ms)
  {
    return;
  }

  active_index++;
  if (active_index >= active_length)
  {
    Buzzer_Stop();
    return;
  }

  step_start_tick = now;
  Buzzer_ApplyStep(&active_pattern[active_index]);
}

void Buzzer_PlayHumanMove(void)
{
  Buzzer_Start(human_move_pattern, (uint8_t)(sizeof(human_move_pattern) / sizeof(human_move_pattern[0])));
}

void Buzzer_PlayAiMove(void)
{
  Buzzer_Start(ai_move_pattern, (uint8_t)(sizeof(ai_move_pattern) / sizeof(ai_move_pattern[0])));
}

void Buzzer_Stop(void)
{
  active_pattern = NULL;
  active_length = 0U;
  active_index = 0U;
  Buzzer_Write(BUZZER_OFF_LEVEL);
}

static void Buzzer_Write(GPIO_PinState level)
{
  HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, level);
}

static void Buzzer_Start(const BuzzerStep *pattern, uint8_t length)
{
  if (pattern == NULL || length == 0U)
  {
    Buzzer_Stop();
    return;
  }

  active_pattern = pattern;
  active_length = length;
  active_index = 0U;
  step_start_tick = HAL_GetTick();
  Buzzer_ApplyStep(&active_pattern[active_index]);
}

static void Buzzer_ApplyStep(const BuzzerStep *step)
{
  if (step == NULL)
  {
    Buzzer_Stop();
    return;
  }

  Buzzer_Write(step->level);
}
