#include "sys.h"
#include "delay.h"
#include "lcd.h"
#include "spi3.h"

#define LCD_TOTAL_BUF_SIZE (LCD_Width * LCD_Height * 2U)
#define LCD_Buf_Size       1152U

static u8 lcd_buf[LCD_Buf_Size];

u16 POINT_COLOR = BLACK;
u16 BACK_COLOR = WHITE;

static void LCD_Gpio_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct;

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    GPIO_InitStruct.Pin = GPIO_PIN_4 | GPIO_PIN_6 | GPIO_PIN_7;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_4 | GPIO_PIN_6 | GPIO_PIN_7, GPIO_PIN_RESET);

    GPIO_InitStruct.Pin = GPIO_PIN_7;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);
    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_7, GPIO_PIN_RESET);

    LCD_CS(0);
    LCD_PWR(0);

    LCD_RST(0);
    delay_ms(120);
    LCD_RST(1);

    SPI3_Init();
}

static void LCD_SPI_Send(u8 *data, u32 size)
{
    while (size > 0U)
    {
        u16 chunk = (size > 0xFFFFU) ? 0xFFFFU : (u16)size;
        SPI3_WriteByte(data, chunk);
        data += chunk;
        size -= chunk;
    }
}

static void LCD_Write_Cmd(u8 cmd)
{
    LCD_DC(0);
    LCD_SPI_Send(&cmd, 1U);
}

static void LCD_Write_Data(u8 data)
{
    LCD_DC(1);
    LCD_SPI_Send(&data, 1U);
}

void LCD_Write_HalfWord(const u16 da)
{
    u8 data[2];

    data[0] = (u8)(da >> 8);
    data[1] = (u8)da;

    LCD_DC(1);
    LCD_SPI_Send(data, 2U);
}

void LCD_Address_Set(u16 x1, u16 y1, u16 x2, u16 y2)
{
    LCD_Write_Cmd(0x2A);
    LCD_Write_Data((u8)(x1 >> 8));
    LCD_Write_Data((u8)x1);
    LCD_Write_Data((u8)(x2 >> 8));
    LCD_Write_Data((u8)x2);

    LCD_Write_Cmd(0x2B);
    LCD_Write_Data((u8)(y1 >> 8));
    LCD_Write_Data((u8)y1);
    LCD_Write_Data((u8)(y2 >> 8));
    LCD_Write_Data((u8)y2);

    LCD_Write_Cmd(0x2C);
}

void LCD_Clear(u16 color)
{
    LCD_Fill(0U, 0U, LCD_Width - 1U, LCD_Height - 1U, color);
}

void LCD_Fill(u16 x_start, u16 y_start, u16 x_end, u16 y_end, u16 color)
{
    u32 size;
    u32 sent = 0U;

    if ((x_start >= LCD_Width) || (y_start >= LCD_Height))
    {
        return;
    }

    if (x_end >= LCD_Width)
    {
        x_end = LCD_Width - 1U;
    }

    if (y_end >= LCD_Height)
    {
        y_end = LCD_Height - 1U;
    }

    if ((x_start > x_end) || (y_start > y_end))
    {
        return;
    }

    for (u32 i = 0U; i < LCD_Buf_Size / 2U; i++)
    {
        lcd_buf[2U * i] = (u8)(color >> 8);
        lcd_buf[2U * i + 1U] = (u8)color;
    }

    size = (u32)(x_end - x_start + 1U) * (u32)(y_end - y_start + 1U) * 2U;
    LCD_Address_Set(x_start, y_start, x_end, y_end);
    LCD_DC(1);

    while (sent < size)
    {
        u32 chunk = size - sent;
        if (chunk > LCD_Buf_Size)
        {
            chunk = LCD_Buf_Size;
        }

        LCD_SPI_Send(lcd_buf, chunk);
        sent += chunk;
    }
}

static void LCD_Draw_ColorPoint_Clipped(int x, int y, u16 color)
{
    if ((x < 0) || (y < 0) || (x >= LCD_Width) || (y >= LCD_Height))
    {
        return;
    }

    LCD_Address_Set((u16)x, (u16)y, (u16)x, (u16)y);
    LCD_Write_HalfWord(color);
}

void LCD_Draw_Point(u16 x, u16 y)
{
    LCD_Draw_ColorPoint_Clipped((int)x, (int)y, POINT_COLOR);
}

void LCD_Draw_ColorPoint(u16 x, u16 y, u16 color)
{
    LCD_Draw_ColorPoint_Clipped((int)x, (int)y, color);
}

void LCD_DrawLine(u16 x1, u16 y1, u16 x2, u16 y2)
{
    int x = (int)x1;
    int y = (int)y1;
    int tx = (int)x2;
    int ty = (int)y2;
    int dx = (x < tx) ? (tx - x) : (x - tx);
    int dy = (y < ty) ? (ty - y) : (y - ty);
    int sx = (x < tx) ? 1 : -1;
    int sy = (y < ty) ? 1 : -1;
    int err = dx - dy;

    while (1)
    {
        int e2;

        LCD_Draw_ColorPoint_Clipped(x, y, POINT_COLOR);

        if ((x == tx) && (y == ty))
        {
            break;
        }

        e2 = err * 2;
        if (e2 > -dy)
        {
            err -= dy;
            x += sx;
        }
        if (e2 < dx)
        {
            err += dx;
            y += sy;
        }
    }
}

static void LCD_Draw_Circle_Points(int x0, int y0, int x, int y)
{
    LCD_Draw_ColorPoint_Clipped(x0 + x, y0 + y, POINT_COLOR);
    LCD_Draw_ColorPoint_Clipped(x0 - x, y0 + y, POINT_COLOR);
    LCD_Draw_ColorPoint_Clipped(x0 + x, y0 - y, POINT_COLOR);
    LCD_Draw_ColorPoint_Clipped(x0 - x, y0 - y, POINT_COLOR);
    LCD_Draw_ColorPoint_Clipped(x0 + y, y0 + x, POINT_COLOR);
    LCD_Draw_ColorPoint_Clipped(x0 - y, y0 + x, POINT_COLOR);
    LCD_Draw_ColorPoint_Clipped(x0 + y, y0 - x, POINT_COLOR);
    LCD_Draw_ColorPoint_Clipped(x0 - y, y0 - x, POINT_COLOR);
}

void LCD_Draw_Circle(u16 x0, u16 y0, u8 r)
{
    int x = 0;
    int y = (int)r;
    int d = 3 - (2 * (int)r);

    while (x <= y)
    {
        LCD_Draw_Circle_Points((int)x0, (int)y0, x, y);

        if (d < 0)
        {
            d += (4 * x) + 6;
        }
        else
        {
            d += 4 * (x - y) + 10;
            y--;
        }
        x++;
    }
}

void LCD_Init(void)
{
    LCD_Gpio_Init();

    delay_ms(120);

    LCD_Write_Cmd(0x11);
    delay_ms(120);

    LCD_Write_Cmd(0x36);
    LCD_Write_Data(0x00);

    LCD_Write_Cmd(0x3A);
    LCD_Write_Data(0x65);

    LCD_Write_Cmd(0xB2);
    LCD_Write_Data(0x0C);
    LCD_Write_Data(0x0C);
    LCD_Write_Data(0x00);
    LCD_Write_Data(0x33);
    LCD_Write_Data(0x33);

    LCD_Write_Cmd(0xB7);
    LCD_Write_Data(0x72);

    LCD_Write_Cmd(0xBB);
    LCD_Write_Data(0x3D);

    LCD_Write_Cmd(0xC0);
    LCD_Write_Data(0x2C);

    LCD_Write_Cmd(0xC2);
    LCD_Write_Data(0x01);

    LCD_Write_Cmd(0xC3);
    LCD_Write_Data(0x19);

    LCD_Write_Cmd(0xC4);
    LCD_Write_Data(0x20);

    LCD_Write_Cmd(0xC6);
    LCD_Write_Data(0x0F);

    LCD_Write_Cmd(0xD0);
    LCD_Write_Data(0xA4);
    LCD_Write_Data(0xA1);

    LCD_Write_Cmd(0xE0);
    LCD_Write_Data(0xD0);
    LCD_Write_Data(0x04);
    LCD_Write_Data(0x0D);
    LCD_Write_Data(0x11);
    LCD_Write_Data(0x13);
    LCD_Write_Data(0x2B);
    LCD_Write_Data(0x3F);
    LCD_Write_Data(0x54);
    LCD_Write_Data(0x4C);
    LCD_Write_Data(0x18);
    LCD_Write_Data(0x0D);
    LCD_Write_Data(0x0B);
    LCD_Write_Data(0x1F);
    LCD_Write_Data(0x23);

    LCD_Write_Cmd(0xE1);
    LCD_Write_Data(0xD0);
    LCD_Write_Data(0x04);
    LCD_Write_Data(0x0C);
    LCD_Write_Data(0x11);
    LCD_Write_Data(0x13);
    LCD_Write_Data(0x2C);
    LCD_Write_Data(0x3F);
    LCD_Write_Data(0x44);
    LCD_Write_Data(0x51);
    LCD_Write_Data(0x2F);
    LCD_Write_Data(0x1F);
    LCD_Write_Data(0x1F);
    LCD_Write_Data(0x20);
    LCD_Write_Data(0x23);

    LCD_Write_Cmd(0x21);
    LCD_Write_Cmd(0x29);

    LCD_Address_Set(0U, 0U, LCD_Width - 1U, LCD_Height - 1U);
    LCD_Clear(WHITE);

    LCD_PWR(1);
}
