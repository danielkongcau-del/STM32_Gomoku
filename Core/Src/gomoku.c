#include "gomoku.h"

#include "buzzer.h"
#include "lcd.h"
#include "reception.h"
#include "usart.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BOARD_SIZE       15U
#define BOARD_MARGIN     8U
#define BOARD_CELL       16U
#define BOARD_LAST       (BOARD_MARGIN + BOARD_CELL * (BOARD_SIZE - 1U))

#define STONE_EMPTY      0U
#define STONE_BLACK      1U
#define STONE_WHITE      2U

#define LED_ON           GPIO_PIN_RESET
#define LED_OFF          GPIO_PIN_SET
#define LED_RED_PIN      GPIO_PIN_7
#define LED_GREEN_PIN    GPIO_PIN_8
#define LED_BLUE_PIN     GPIO_PIN_9
#define LED_BLINK_MS     350U
#define PC_READY_TIMEOUT_MS 3000U
#define CELL_REDRAW_RADIUS 9U
#define WIN_LED_STEP_MS 180U

#define COLOR_BOARD      0xDDA0U
#define COLOR_GRID       0x4A20U
#define COLOR_CURSOR     0x001FU
#define COLOR_WAIT       0xFFE0U
#define COLOR_OVER       0xF800U

#define GOMOKU_EVENT_CONFIRM  (1UL << 0)
#define GOMOKU_EVENT_NEXT_X   (1UL << 1)
#define GOMOKU_EVENT_NEXT_Y   (1UL << 2)
#define GOMOKU_EVENT_RESET    (1UL << 3)

#define BUTTON_DEBOUNCE_MS    35U
#define BUTTON_SAMPLE_MS      5U
#define BUTTON_COUNT          4U

typedef enum
{
  GAME_LOCAL_TURN = 0,
  GAME_AI_THINKING,
  GAME_OVER
} GameState;

typedef struct
{
  GPIO_TypeDef *port;
  uint16_t pin;
  GPIO_PinState active_state;
  uint32_t event;
  GPIO_PinState raw_state;
  GPIO_PinState stable_state;
  uint32_t raw_changed_tick;
  uint8_t armed;
} ButtonDebounce;

static ButtonDebounce buttons[BUTTON_COUNT] =
{
  {GPIOD, GPIO_PIN_10, GPIO_PIN_RESET, GOMOKU_EVENT_CONFIRM, GPIO_PIN_SET, GPIO_PIN_SET, 0U, 1U},
  {GPIOD, GPIO_PIN_9,  GPIO_PIN_RESET, GOMOKU_EVENT_NEXT_X,  GPIO_PIN_SET, GPIO_PIN_SET, 0U, 1U},
  {GPIOD, GPIO_PIN_8,  GPIO_PIN_RESET, GOMOKU_EVENT_NEXT_Y,  GPIO_PIN_SET, GPIO_PIN_SET, 0U, 1U},
  {GPIOC, GPIO_PIN_13, GPIO_PIN_SET,   GOMOKU_EVENT_RESET,   GPIO_PIN_RESET, GPIO_PIN_RESET, 0U, 1U}
};

static uint8_t board[BOARD_SIZE][BOARD_SIZE];
static uint8_t cursor_x;
static uint8_t cursor_y;
static uint8_t local_color;
static uint8_t ai_color;
static uint8_t move_count;
static uint8_t last_x;
static uint8_t last_y;
static uint8_t has_last;
static uint8_t pc_ready;
static uint8_t pc_busy;
static uint8_t led_celebrate;
static uint32_t last_pc_tick;
static GameState game_state;
static volatile uint32_t button_events;
static volatile uint16_t button_edge_flags;
static uint32_t last_button_sample_tick;
static uint8_t buttons_initialized;
static uint32_t last_remote_tick;
static uint8_t remote_latched_key;
static char status_text[32];

static void Game_Reset(uint8_t notify_pc);
static void Init_Buttons(void);
static void Debounce_Buttons(void);
static void Queue_ButtonEvent(uint32_t event);
static void Handle_ButtonEvents(void);
static void Handle_RemoteCommand(void);
static void Handle_UartCommand(void);
static void Apply_RemoteKey(uint8_t key);
static void Cursor_Move(int8_t dx, int8_t dy);
static void Local_ConfirmMove(void);
static void Request_AiFirst(void);
static void Process_PcLine(char *line);
static void Handle_PcAiFirst(void);
static void Handle_HumanMove(uint8_t x, uint8_t y);
static void Handle_AiMove(uint8_t x, uint8_t y);
static uint8_t Place_Stone(uint8_t x, uint8_t y, uint8_t color);
static uint8_t Has_Win(uint8_t x, uint8_t y, uint8_t color);
static uint8_t Parse_Move(const char *text, uint8_t *x, uint8_t *y);
static uint8_t Starts_With(const char *text, const char *prefix);
static void Send_Line(const char *line);
static void Send_Move(uint8_t x, uint8_t y);
static void Set_Status(const char *text);
static void Finish_Game(const char *reason);
static void Draw_Board(uint8_t full);
static void Draw_Grid(void);
static void Draw_All_Stones(void);
static void Redraw_Cell(uint8_t x, uint8_t y);
static void Draw_Stone(uint8_t x, uint8_t y, uint8_t color);
static void Draw_Cursor(void);
static void Draw_Frame(uint16_t color);
static void Fill_Circle(uint16_t cx, uint16_t cy, uint16_t r, uint16_t color);
static uint8_t Is_Star_Point(uint8_t x, uint8_t y);
static uint16_t Cell_X(uint8_t x);
static uint16_t Cell_Y(uint8_t y);
static void Mark_PcReady(void);
static uint8_t Pc_IsReady(void);
static void Update_Leds(void);
static void Led_SetRgb(uint8_t red, uint8_t green, uint8_t blue);
static void Led_Write(uint16_t pin, uint8_t on);

void Gomoku_Init(void)
{
  Init_Buttons();
  Game_Reset(0U);
  Send_Line("NEW");
  printf("\r\n[BOOT] STM32 Gomoku ready\r\n");
  printf("[KEY] KEY0 place, KEY1 x, KEY2 y, WK_UP reset\r\n");
  printf("[IR] arrows move, PLAY/5 place, POWER AI first, DELETE reset\r\n");
}

void Gomoku_Task(void)
{
  Debounce_Buttons();
  Handle_ButtonEvents();
  Handle_RemoteCommand();
  Handle_UartCommand();
  Update_Leds();
}

void Gomoku_OnButtonEdge(uint16_t gpio_pin)
{
  button_edge_flags |= gpio_pin;
}

static void Game_Reset(uint8_t notify_pc)
{
  Buzzer_Stop();
  memset(board, 0, sizeof(board));
  cursor_x = BOARD_SIZE / 2U;
  cursor_y = BOARD_SIZE / 2U;
  local_color = STONE_BLACK;
  ai_color = STONE_WHITE;
  move_count = 0U;
  last_x = 0U;
  last_y = 0U;
  has_last = 0U;
  game_state = GAME_LOCAL_TURN;
  pc_ready = 0U;
  pc_busy = 0U;
  led_celebrate = 0U;
  last_pc_tick = 0U;
  Set_Status("New game");
  Draw_Board(1U);

  if (notify_pc != 0U)
  {
    Send_Line("NEW");
  }
}

static void Init_Buttons(void)
{
  uint32_t now = HAL_GetTick();

  for (uint8_t i = 0U; i < BUTTON_COUNT; i++)
  {
    GPIO_PinState raw = HAL_GPIO_ReadPin(buttons[i].port, buttons[i].pin);
    buttons[i].raw_state = raw;
    buttons[i].stable_state = raw;
    buttons[i].raw_changed_tick = now;
    buttons[i].armed = (raw == buttons[i].active_state) ? 0U : 1U;
  }

  last_button_sample_tick = now;
  buttons_initialized = 1U;
}

static void Debounce_Buttons(void)
{
  uint32_t now = HAL_GetTick();
  uint16_t edges;

  if (buttons_initialized == 0U)
  {
    Init_Buttons();
  }

  __disable_irq();
  edges = button_edge_flags;
  button_edge_flags = 0U;
  __enable_irq();

  if (edges != 0U)
  {
    last_button_sample_tick = now - BUTTON_SAMPLE_MS;
  }

  if ((now - last_button_sample_tick) < BUTTON_SAMPLE_MS)
  {
    return;
  }
  last_button_sample_tick = now;

  for (uint8_t i = 0U; i < BUTTON_COUNT; i++)
  {
    GPIO_PinState raw = HAL_GPIO_ReadPin(buttons[i].port, buttons[i].pin);

    if (raw != buttons[i].raw_state)
    {
      buttons[i].raw_state = raw;
      buttons[i].raw_changed_tick = now;
      continue;
    }

    if (raw == buttons[i].stable_state)
    {
      continue;
    }

    if ((now - buttons[i].raw_changed_tick) < BUTTON_DEBOUNCE_MS)
    {
      continue;
    }

    buttons[i].stable_state = raw;

    if (raw == buttons[i].active_state)
    {
      if (buttons[i].armed != 0U)
      {
        buttons[i].armed = 0U;
        Queue_ButtonEvent(buttons[i].event);
      }
    }
    else
    {
      buttons[i].armed = 1U;
    }
  }
}

static void Queue_ButtonEvent(uint32_t event)
{
  button_events |= event;
}

static void Handle_ButtonEvents(void)
{
  uint32_t events;

  __disable_irq();
  events = button_events;
  button_events &= ~events;
  __enable_irq();

  if ((events & GOMOKU_EVENT_RESET) != 0U)
  {
    Game_Reset(1U);
  }
  if ((events & GOMOKU_EVENT_NEXT_X) != 0U)
  {
    Cursor_Move(1, 0);
  }
  if ((events & GOMOKU_EVENT_NEXT_Y) != 0U)
  {
    Cursor_Move(0, 1);
  }
  if ((events & GOMOKU_EVENT_CONFIRM) != 0U)
  {
    Local_ConfirmMove();
  }
}

static void Handle_RemoteCommand(void)
{
  uint8_t key = Remote_Scan();
  uint32_t now;

  if (key == 0U)
  {
    remote_latched_key = 0U;
    return;
  }

  now = HAL_GetTick();
  if (key == remote_latched_key && (now - last_remote_tick) < 120U)
  {
    return;
  }

  last_remote_tick = now;
  remote_latched_key = key;
  Apply_RemoteKey(key);
}

static void Handle_UartCommand(void)
{
  char line[USART_REC_LEN + 1U];

  while (USART1_ReadLine(line, sizeof(line)) != 0U)
  {
    Process_PcLine(line);
  }
}

static void Apply_RemoteKey(uint8_t key)
{
  switch (key)
  {
    case IR_KEY_LEFT:
    case IR_KEY_4:
      Cursor_Move(-1, 0);
      break;

    case IR_KEY_RIGHT:
    case IR_KEY_6:
      Cursor_Move(1, 0);
      break;

    case IR_KEY_UP:
    case IR_KEY_2:
      Cursor_Move(0, -1);
      break;

    case IR_KEY_DOWN:
    case IR_KEY_8:
      Cursor_Move(0, 1);
      break;

    case IR_KEY_PLAY:
    case IR_KEY_5:
      Local_ConfirmMove();
      break;

    case IR_KEY_POWER:
      Request_AiFirst();
      break;

    case IR_KEY_DELETE:
    case IR_KEY_0:
      Game_Reset(1U);
      break;

    default:
      break;
  }
}

static void Cursor_Move(int8_t dx, int8_t dy)
{
  uint8_t old_x = cursor_x;
  uint8_t old_y = cursor_y;
  int16_t next_x;
  int16_t next_y;

  if (game_state == GAME_AI_THINKING)
  {
    return;
  }

  next_x = (int16_t)cursor_x + dx;
  next_y = (int16_t)cursor_y + dy;

  if (next_x < 0)
  {
    next_x = BOARD_SIZE - 1U;
  }
  else if (next_x >= (int16_t)BOARD_SIZE)
  {
    next_x = 0;
  }

  if (next_y < 0)
  {
    next_y = BOARD_SIZE - 1U;
  }
  else if (next_y >= (int16_t)BOARD_SIZE)
  {
    next_y = 0;
  }

  cursor_x = (uint8_t)next_x;
  cursor_y = (uint8_t)next_y;

  if (old_x != cursor_x || old_y != cursor_y)
  {
    Redraw_Cell(old_x, old_y);
    Redraw_Cell(cursor_x, cursor_y);
    Draw_Board(0U);
  }
}

static void Local_ConfirmMove(void)
{
  char msg[32];

  if (game_state == GAME_OVER)
  {
    Set_Status("Game over");
    return;
  }

  if (game_state != GAME_LOCAL_TURN)
  {
    Set_Status("Wait AI");
    return;
  }

  if (Pc_IsReady() == 0U)
  {
    Set_Status("No PC");
    Send_Line("PING");
    return;
  }

  if (pc_busy != 0U)
  {
    Set_Status("PC busy");
    return;
  }

  if (Place_Stone(cursor_x, cursor_y, local_color) == 0U)
  {
    Set_Status("Occupied");
    return;
  }
  Buzzer_PlayHumanMove();

  snprintf(msg, sizeof(msg), "Local %u,%u", cursor_x, cursor_y);
  Set_Status(msg);
  Send_Move(cursor_x, cursor_y);
  pc_busy = 1U;

  if (Has_Win(cursor_x, cursor_y, local_color) != 0U)
  {
    Finish_Game("Local wins");
    return;
  }

  if (move_count >= BOARD_SIZE * BOARD_SIZE)
  {
    Finish_Game("Draw");
    return;
  }

  game_state = GAME_AI_THINKING;
  Redraw_Cell(cursor_x, cursor_y);
  Draw_Board(0U);
}

static void Request_AiFirst(void)
{
  if (move_count != 0U || game_state == GAME_AI_THINKING)
  {
    return;
  }

  if (Pc_IsReady() == 0U)
  {
    Set_Status("No PC");
    Send_Line("PING");
    return;
  }

  if (pc_busy != 0U)
  {
    Set_Status("PC busy");
    return;
  }

  local_color = STONE_WHITE;
  ai_color = STONE_BLACK;
  pc_busy = 1U;
  game_state = GAME_AI_THINKING;
  Set_Status("AI first");
  Send_Line("BEGIN");
  Redraw_Cell(cursor_x, cursor_y);
  Draw_Board(0U);
}

static void Process_PcLine(char *line)
{
  uint8_t x;
  uint8_t y;

  while (*line == ' ' || *line == '\t')
  {
    line++;
  }

  Mark_PcReady();

  if (Starts_With(line, "READY") != 0U)
  {
    pc_busy = 0U;
    Set_Status("PC ready");
    return;
  }

  if (Starts_With(line, "PING") != 0U)
  {
    Send_Line("PONG");
    return;
  }

  if (Starts_With(line, "PONG") != 0U)
  {
    Set_Status("PONG");
    return;
  }

  if (Starts_With(line, "BUSY") != 0U || Starts_With(line, "LOADING") != 0U)
  {
    pc_busy = 1U;
    Set_Status("PC busy");
    return;
  }

  if (Starts_With(line, "ERR") != 0U)
  {
    pc_busy = 0U;
    Set_Status("PC error");
    if (game_state == GAME_AI_THINKING)
    {
      game_state = GAME_LOCAL_TURN;
      Redraw_Cell(cursor_x, cursor_y);
      Draw_Board(0U);
    }
    return;
  }

  if (Starts_With(line, "NEW") != 0U || Starts_With(line, "RESET") != 0U)
  {
    Game_Reset(0U);
    Mark_PcReady();
    pc_busy = 0U;
    Set_Status("PC ready");
    return;
  }

  if (Starts_With(line, "AI_FIRST") != 0U)
  {
    Handle_PcAiFirst();
    return;
  }

  if (Starts_With(line, "HUMAN") != 0U && Parse_Move(line + 5, &x, &y) != 0U)
  {
    Handle_HumanMove(x, y);
    return;
  }

  if (Starts_With(line, "LOCAL") != 0U && Parse_Move(line + 5, &x, &y) != 0U)
  {
    Handle_HumanMove(x, y);
    return;
  }

  if (Starts_With(line, "MOVE") != 0U && Parse_Move(line + 4, &x, &y) != 0U)
  {
    Handle_HumanMove(x, y);
    return;
  }

  if (Starts_With(line, "AI") != 0U && Parse_Move(line + 2, &x, &y) != 0U)
  {
    Handle_AiMove(x, y);
    return;
  }

  if (Parse_Move(line, &x, &y) != 0U)
  {
    Handle_AiMove(x, y);
  }
}

static void Handle_PcAiFirst(void)
{
  Game_Reset(0U);
  Mark_PcReady();
  local_color = STONE_WHITE;
  ai_color = STONE_BLACK;
  pc_busy = 1U;
  game_state = GAME_AI_THINKING;
  Set_Status("AI first");
  Send_Line("ACK AI_FIRST");
  Redraw_Cell(cursor_x, cursor_y);
  Draw_Board(0U);
}

static void Handle_HumanMove(uint8_t x, uint8_t y)
{
  char msg[32];
  uint8_t old_cursor_x = cursor_x;
  uint8_t old_cursor_y = cursor_y;

  if (game_state == GAME_OVER)
  {
    Send_Line("ERR game over");
    return;
  }

  if (game_state != GAME_LOCAL_TURN)
  {
    Set_Status("Wait AI");
    Send_Line("ERR wait ai");
    return;
  }

  if (Place_Stone(x, y, local_color) == 0U)
  {
    Set_Status("Bad human");
    Send_Line("ERR bad human");
    return;
  }
  Buzzer_PlayHumanMove();

  cursor_x = x;
  cursor_y = y;
  if (old_cursor_x != cursor_x || old_cursor_y != cursor_y)
  {
    Redraw_Cell(old_cursor_x, old_cursor_y);
  }

  snprintf(msg, sizeof(msg), "Human %u,%u", x, y);
  Set_Status(msg);
  snprintf(msg, sizeof(msg), "ACK %u %u", x, y);
  Send_Line(msg);

  if (Has_Win(x, y, local_color) != 0U)
  {
    Finish_Game("Local wins");
    return;
  }

  if (move_count >= BOARD_SIZE * BOARD_SIZE)
  {
    Finish_Game("Draw");
    return;
  }

  game_state = GAME_AI_THINKING;
  pc_busy = 1U;
  Redraw_Cell(cursor_x, cursor_y);
  Draw_Board(0U);
}

static void Handle_AiMove(uint8_t x, uint8_t y)
{
  char msg[32];

  if (game_state == GAME_OVER)
  {
    pc_busy = 0U;
    Send_Line("ERR game over");
    return;
  }

  if (game_state != GAME_AI_THINKING && move_count != 0U)
  {
    pc_busy = 0U;
    Send_Line("ERR bad ai state");
    return;
  }

  if (move_count == 0U)
  {
    ai_color = STONE_BLACK;
    local_color = STONE_WHITE;
  }

  if (Place_Stone(x, y, ai_color) == 0U)
  {
    pc_busy = 0U;
    Set_Status("Bad AI move");
    Send_Line("ERR bad ai");
    game_state = GAME_LOCAL_TURN;
    Redraw_Cell(cursor_x, cursor_y);
    Draw_Board(0U);
    return;
  }
  Buzzer_PlayAiMove();

  snprintf(msg, sizeof(msg), "AI %u,%u", x, y);
  Set_Status(msg);
  snprintf(msg, sizeof(msg), "ACK AI %u %u", x, y);
  Send_Line(msg);
  pc_busy = 0U;

  if (Has_Win(x, y, ai_color) != 0U)
  {
    Finish_Game("AI wins");
    return;
  }

  if (move_count >= BOARD_SIZE * BOARD_SIZE)
  {
    Finish_Game("Draw");
    return;
  }

  game_state = GAME_LOCAL_TURN;
  Redraw_Cell(cursor_x, cursor_y);
  Draw_Board(0U);
}

static uint8_t Place_Stone(uint8_t x, uint8_t y, uint8_t color)
{
  uint8_t prev_has = has_last;
  uint8_t prev_x = last_x;
  uint8_t prev_y = last_y;

  if (x >= BOARD_SIZE || y >= BOARD_SIZE || board[y][x] != STONE_EMPTY)
  {
    return 0U;
  }

  board[y][x] = color;
  last_x = x;
  last_y = y;
  has_last = 1U;
  move_count++;
  if (prev_has != 0U)
  {
    Redraw_Cell(prev_x, prev_y);
  }
  Redraw_Cell(x, y);
  Draw_Board(0U);
  return 1U;
}

static uint8_t Has_Win(uint8_t x, uint8_t y, uint8_t color)
{
  static const int8_t dirs[4][2] =
  {
    {1, 0},
    {0, 1},
    {1, 1},
    {1, -1}
  };

  for (uint8_t i = 0U; i < 4U; i++)
  {
    uint8_t count = 1U;
    int8_t dx = dirs[i][0];
    int8_t dy = dirs[i][1];

    for (int8_t sign = -1; sign <= 1; sign += 2)
    {
      int16_t nx = (int16_t)x + (int16_t)dx * sign;
      int16_t ny = (int16_t)y + (int16_t)dy * sign;

      while (nx >= 0 && nx < (int16_t)BOARD_SIZE &&
             ny >= 0 && ny < (int16_t)BOARD_SIZE &&
             board[ny][nx] == color)
      {
        count++;
        nx += (int16_t)dx * sign;
        ny += (int16_t)dy * sign;
      }
    }

    if (count >= 5U)
    {
      return 1U;
    }
  }

  return 0U;
}

static uint8_t Parse_Move(const char *text, uint8_t *x, uint8_t *y)
{
  char *end;
  long parsed_x;
  long parsed_y;

  while (*text == ' ' || *text == '\t' || *text == ',')
  {
    text++;
  }

  parsed_x = strtol(text, &end, 10);
  if (end == text)
  {
    return 0U;
  }

  while (*end == ' ' || *end == '\t' || *end == ',')
  {
    end++;
  }

  parsed_y = strtol(end, &end, 10);
  if (parsed_x < 0 || parsed_x >= (long)BOARD_SIZE ||
      parsed_y < 0 || parsed_y >= (long)BOARD_SIZE)
  {
    return 0U;
  }

  *x = (uint8_t)parsed_x;
  *y = (uint8_t)parsed_y;
  return 1U;
}

static uint8_t Starts_With(const char *text, const char *prefix)
{
  while (*prefix != '\0')
  {
    if (toupper((unsigned char)*text) != toupper((unsigned char)*prefix))
    {
      return 0U;
    }
    text++;
    prefix++;
  }
  return 1U;
}

static void Send_Line(const char *line)
{
  USART1_WriteString(line);
  USART1_WriteString("\r\n");
  printf("[TX] %s\r\n", line);
}

static void Send_Move(uint8_t x, uint8_t y)
{
  char line[20];
  snprintf(line, sizeof(line), "MOVE %u %u", x, y);
  Send_Line(line);
}

static void Set_Status(const char *text)
{
  if (text == NULL)
  {
    return;
  }

  strncpy(status_text, text, sizeof(status_text) - 1U);
  status_text[sizeof(status_text) - 1U] = '\0';
  printf("[STATE] %s\r\n", status_text);
}

static void Finish_Game(const char *reason)
{
  game_state = GAME_OVER;
  pc_busy = 0U;
  led_celebrate = (strstr(reason, "wins") != NULL) ? 1U : 0U;
  Set_Status(reason);
  Redraw_Cell(cursor_x, cursor_y);
  Draw_Board(0U);
}

static void Draw_Board(uint8_t full)
{
  if (full != 0U)
  {
    LCD_Clear(COLOR_BOARD);
    Draw_Grid();
    Draw_All_Stones();
  }

  if (game_state == GAME_OVER)
  {
    Draw_Frame(COLOR_OVER);
  }
  else if (game_state == GAME_AI_THINKING)
  {
    Draw_Frame(COLOR_WAIT);
  }
  else
  {
    Draw_Frame(COLOR_CURSOR);
    Draw_Cursor();
  }
}

static void Draw_Grid(void)
{
  POINT_COLOR = COLOR_GRID;
  for (uint8_t i = 0U; i < BOARD_SIZE; i++)
  {
    uint16_t pos = BOARD_MARGIN + (uint16_t)i * BOARD_CELL;
    LCD_DrawLine(BOARD_MARGIN, pos, BOARD_LAST, pos);
    LCD_DrawLine(pos, BOARD_MARGIN, pos, BOARD_LAST);
  }

  Fill_Circle(Cell_X(3U), Cell_Y(3U), 2U, COLOR_GRID);
  Fill_Circle(Cell_X(7U), Cell_Y(7U), 2U, COLOR_GRID);
  Fill_Circle(Cell_X(11U), Cell_Y(11U), 2U, COLOR_GRID);
  Fill_Circle(Cell_X(3U), Cell_Y(11U), 2U, COLOR_GRID);
  Fill_Circle(Cell_X(11U), Cell_Y(3U), 2U, COLOR_GRID);
}

static void Draw_All_Stones(void)
{
  for (uint8_t y = 0U; y < BOARD_SIZE; y++)
  {
    for (uint8_t x = 0U; x < BOARD_SIZE; x++)
    {
      if (board[y][x] != STONE_EMPTY)
      {
        Draw_Stone(x, y, board[y][x]);
      }
    }
  }
}

static void Redraw_Cell(uint8_t x, uint8_t y)
{
  uint16_t cx = Cell_X(x);
  uint16_t cy = Cell_Y(y);
  uint16_t x0 = (cx > CELL_REDRAW_RADIUS) ? (cx - CELL_REDRAW_RADIUS) : 0U;
  uint16_t y0 = (cy > CELL_REDRAW_RADIUS) ? (cy - CELL_REDRAW_RADIUS) : 0U;
  uint16_t x1 = ((cx + CELL_REDRAW_RADIUS) < LCD_Width) ? (cx + CELL_REDRAW_RADIUS) : (LCD_Width - 1U);
  uint16_t y1 = ((cy + CELL_REDRAW_RADIUS) < LCD_Height) ? (cy + CELL_REDRAW_RADIUS) : (LCD_Height - 1U);
  uint16_t line_x0 = (x0 < BOARD_MARGIN) ? BOARD_MARGIN : x0;
  uint16_t line_y0 = (y0 < BOARD_MARGIN) ? BOARD_MARGIN : y0;
  uint16_t line_x1 = (x1 > BOARD_LAST) ? BOARD_LAST : x1;
  uint16_t line_y1 = (y1 > BOARD_LAST) ? BOARD_LAST : y1;

  LCD_Fill(x0, y0, x1, y1, COLOR_BOARD);

  POINT_COLOR = COLOR_GRID;
  LCD_DrawLine(line_x0, cy, line_x1, cy);
  LCD_DrawLine(cx, line_y0, cx, line_y1);

  if (Is_Star_Point(x, y) != 0U)
  {
    Fill_Circle(cx, cy, 2U, COLOR_GRID);
  }

  if (board[y][x] != STONE_EMPTY)
  {
    Draw_Stone(x, y, board[y][x]);
  }

  if (game_state == GAME_LOCAL_TURN && cursor_x == x && cursor_y == y)
  {
    Draw_Cursor();
  }
}

static void Draw_Stone(uint8_t x, uint8_t y, uint8_t color)
{
  uint16_t cx = Cell_X(x);
  uint16_t cy = Cell_Y(y);

  if (color == STONE_BLACK)
  {
    Fill_Circle(cx, cy, 6U, BLACK);
    POINT_COLOR = GRAY;
    LCD_Draw_Circle(cx, cy, 6U);
  }
  else if (color == STONE_WHITE)
  {
    Fill_Circle(cx, cy, 6U, WHITE);
    POINT_COLOR = BLACK;
    LCD_Draw_Circle(cx, cy, 6U);
  }

  if (has_last != 0U && last_x == x && last_y == y)
  {
    POINT_COLOR = (color == STONE_BLACK) ? WHITE : BLACK;
    LCD_Draw_Circle(cx, cy, 3U);
  }
}

static void Draw_Cursor(void)
{
  POINT_COLOR = COLOR_CURSOR;
  LCD_Draw_Circle(Cell_X(cursor_x), Cell_Y(cursor_y), 8U);
}

static void Draw_Frame(uint16_t color)
{
  LCD_Fill(0, 0, LCD_Width - 1U, 2U, color);
  LCD_Fill(0, LCD_Height - 3U, LCD_Width - 1U, LCD_Height - 1U, color);
  LCD_Fill(0, 0, 2U, LCD_Height - 1U, color);
  LCD_Fill(LCD_Width - 3U, 0, LCD_Width - 1U, LCD_Height - 1U, color);
}

static void Fill_Circle(uint16_t cx, uint16_t cy, uint16_t r, uint16_t color)
{
  int16_t rr = (int16_t)r;

  for (int16_t dy = -rr; dy <= rr; dy++)
  {
    for (int16_t dx = -rr; dx <= rr; dx++)
    {
      if ((dx * dx + dy * dy) <= (rr * rr))
      {
        int16_t px = (int16_t)cx + dx;
        int16_t py = (int16_t)cy + dy;
        if (px >= 0 && px < (int16_t)LCD_Width && py >= 0 && py < (int16_t)LCD_Height)
        {
          LCD_Draw_ColorPoint((uint16_t)px, (uint16_t)py, color);
        }
      }
    }
  }
}

static uint8_t Is_Star_Point(uint8_t x, uint8_t y)
{
  if (x == 7U && y == 7U)
  {
    return 1U;
  }

  if ((x == 3U || x == 11U) && (y == 3U || y == 11U))
  {
    return 1U;
  }

  return 0U;
}

static uint16_t Cell_X(uint8_t x)
{
  return BOARD_MARGIN + (uint16_t)x * BOARD_CELL;
}

static uint16_t Cell_Y(uint8_t y)
{
  return BOARD_MARGIN + (uint16_t)y * BOARD_CELL;
}

static void Mark_PcReady(void)
{
  pc_ready = 1U;
  last_pc_tick = HAL_GetTick();
}

static uint8_t Pc_IsReady(void)
{
  if (pc_ready == 0U)
  {
    return 0U;
  }

  if ((HAL_GetTick() - last_pc_tick) > PC_READY_TIMEOUT_MS)
  {
    pc_ready = 0U;
    pc_busy = 0U;
    return 0U;
  }

  return 1U;
}

static void Update_Leds(void)
{
  uint8_t blink = ((HAL_GetTick() / LED_BLINK_MS) % 2U) != 0U;

  if (led_celebrate != 0U)
  {
    switch ((HAL_GetTick() / WIN_LED_STEP_MS) % 6U)
    {
      case 0U:
        Led_SetRgb(1U, 0U, 0U);
        break;
      case 1U:
        Led_SetRgb(0U, 1U, 0U);
        break;
      case 2U:
        Led_SetRgb(0U, 0U, 1U);
        break;
      case 3U:
        Led_SetRgb(1U, 1U, 0U);
        break;
      case 4U:
        Led_SetRgb(0U, 1U, 1U);
        break;
      default:
        Led_SetRgb(1U, 0U, 1U);
        break;
    }
  }
  else if (Pc_IsReady() == 0U)
  {
    Led_SetRgb(blink, 0U, 0U);
  }
  else if (pc_busy != 0U)
  {
    Led_SetRgb(0U, 0U, blink);
  }
  else
  {
    Led_SetRgb(0U, 1U, 0U);
  }
}

static void Led_SetRgb(uint8_t red, uint8_t green, uint8_t blue)
{
  Led_Write(LED_RED_PIN, red);
  Led_Write(LED_GREEN_PIN, green);
  Led_Write(LED_BLUE_PIN, blue);
}

static void Led_Write(uint16_t pin, uint8_t on)
{
  HAL_GPIO_WritePin(GPIOE, pin, on ? LED_ON : LED_OFF);
}
