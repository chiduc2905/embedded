/**
  ******************************************************************************
  * @file           : lcd_i2c.c
  * @brief          : LCD 1602 I2C (PCF8574) Driver - Based on alixahedi library
  ******************************************************************************
  * @attention
  *
  * Rewritten based on: https://github.com/alixahedi/I2C-LCD-STM32
  * Pin mapping (PCF8574 to LCD):
  * - P0: RS, P1: RW, P2: EN, P3: Backlight, P4-P7: D4-D7
  *
  ******************************************************************************
  */

#include "lcd_i2c.h"
#include <string.h>
#include <stdio.h>
#include "cmsis_os.h"

/* Private defines */
#define LCD_BACKLIGHT   0x08
#define LCD_NOBACKLIGHT 0x00
#define LCD_EN          0x04    /* Enable bit */
#define LCD_RW          0x02    /* Read/Write bit */
#define LCD_RS          0x01    /* Register select bit */

/* LCD Commands */
#define LCD_CLEARDISPLAY    0x01
#define LCD_RETURNHOME      0x02
#define LCD_ENTRYMODESET    0x04
#define LCD_DISPLAYCONTROL  0x08
#define LCD_CURSORSHIFT     0x10
#define LCD_FUNCTIONSET     0x20
#define LCD_SETCGRAMADDR    0x40
#define LCD_SETDDRAMADDR    0x80

/* Entry Mode flags */
#define LCD_ENTRYRIGHT          0x00
#define LCD_ENTRYLEFT           0x02
#define LCD_ENTRYSHIFTINCREMENT 0x01
#define LCD_ENTRYSHIFTDECREMENT 0x00

/* Display Control flags */
#define LCD_DISPLAYON   0x04
#define LCD_DISPLAYOFF  0x00
#define LCD_CURSORON    0x02
#define LCD_CURSOROFF   0x00
#define LCD_BLINKON     0x01
#define LCD_BLINKOFF    0x00

/* Function Set flags */
#define LCD_8BITMODE    0x10
#define LCD_4BITMODE    0x00
#define LCD_2LINE       0x08
#define LCD_1LINE       0x00
#define LCD_5x10DOTS    0x04
#define LCD_5x8DOTS     0x00

/* Private variables */
static uint8_t _backlightval = LCD_BACKLIGHT;

/* ========== CORE I2C FUNCTIONS ========== */

/**
  * @brief  Write byte to I2C expander
  */
static void lcd_write_i2c(LCD_HandleTypeDef *hlcd, uint8_t data)
{
    uint8_t buf = data | _backlightval;
    HAL_I2C_Master_Transmit(hlcd->hi2c, hlcd->address, &buf, 1, 100);
}

/**
  * @brief  Pulse Enable pin
  */
static void lcd_pulse_enable(LCD_HandleTypeDef *hlcd, uint8_t data)
{
    lcd_write_i2c(hlcd, data | LCD_EN);  /* EN high */
    HAL_Delay(1);                         /* Enable pulse must be >450ns */
    
    lcd_write_i2c(hlcd, data & ~LCD_EN); /* EN low */
    HAL_Delay(1);                         /* Commands need >37us to settle */
}

/**
  * @brief  Write 4 bits to LCD
  */
static void lcd_write4bits(LCD_HandleTypeDef *hlcd, uint8_t value)
{
    lcd_write_i2c(hlcd, value);
    lcd_pulse_enable(hlcd, value);
}

/**
  * @brief  Send command or data to LCD
  */
static void lcd_send(LCD_HandleTypeDef *hlcd, uint8_t value, uint8_t mode)
{
    uint8_t highnib = value & 0xF0;
    uint8_t lownib = (value << 4) & 0xF0;
    
    lcd_write4bits(hlcd, highnib | mode);
    lcd_write4bits(hlcd, lownib | mode);
}

/**
  * @brief  Send command to LCD (RS=0)
  */
static void lcd_command(LCD_HandleTypeDef *hlcd, uint8_t cmd)
{
    lcd_send(hlcd, cmd, 0);
}

/**
  * @brief  Send data to LCD (RS=1)
  */
static void lcd_data(LCD_HandleTypeDef *hlcd, uint8_t data)
{
    lcd_send(hlcd, data, LCD_RS);
}

/* ========== PUBLIC API ========== */

/**
  * @brief  Initialize the LCD
  * @param  hlcd: LCD handle pointer
  * @param  hi2c: I2C handle pointer
  * @param  address: I2C address (8-bit, already shifted)
  * @retval HAL_StatusTypeDef
  */
HAL_StatusTypeDef LCD_Init(LCD_HandleTypeDef *hlcd, I2C_HandleTypeDef *hi2c, uint8_t address)
{
    hlcd->hi2c = hi2c;
    hlcd->address = address;
    hlcd->backlight = LCD_BACKLIGHT_ON;
    hlcd->error_count = 0;
    _backlightval = LCD_BACKLIGHT;
    
    /* Check if device is present */
    if (HAL_I2C_IsDeviceReady(hi2c, address, 3, 100) != HAL_OK)
    {
        hlcd->error_count++;
        return HAL_ERROR;
    }
    
    /* Wait for LCD to power up (>40ms) */
    HAL_Delay(50);
    
    /* Start in 8-bit mode, try to set 4-bit mode */
    lcd_write_i2c(hlcd, _backlightval);  /* Reset expander, backlight on */
    HAL_Delay(1000);  /* Wait >1 second for LCD to stabilize */
    
    /* HD44780 initialization sequence for 4-bit mode */
    /* See page 46 of HD44780 datasheet */
    
    /* Step 1: Send 0x03 three times */
    lcd_write4bits(hlcd, 0x30);  /* 0011 xxxx */
    HAL_Delay(5);                /* Wait >4.1ms */
    
    lcd_write4bits(hlcd, 0x30);  /* 0011 xxxx */
    HAL_Delay(5);                /* Wait >4.1ms */
    
    lcd_write4bits(hlcd, 0x30);  /* 0011 xxxx */
    HAL_Delay(1);                /* Wait >150us */
    
    /* Step 2: Set 4-bit mode */
    lcd_write4bits(hlcd, 0x20);  /* 0010 xxxx - Set to 4-bit mode */
    HAL_Delay(1);
    
    /* Now we can send commands in 4-bit mode */
    
    /* Function set: 4-bit, 2-line, 5x8 dots */
    lcd_command(hlcd, LCD_FUNCTIONSET | LCD_4BITMODE | LCD_2LINE | LCD_5x8DOTS);
    HAL_Delay(1);
    
    /* Display control: display on, cursor off, blink off */
    lcd_command(hlcd, LCD_DISPLAYCONTROL | LCD_DISPLAYON | LCD_CURSOROFF | LCD_BLINKOFF);
    HAL_Delay(1);
    
    /* Clear display */
    LCD_Clear(hlcd);
    
    /* Entry mode: left to right */
    lcd_command(hlcd, LCD_ENTRYMODESET | LCD_ENTRYLEFT | LCD_ENTRYSHIFTDECREMENT);
    HAL_Delay(1);
    
    /* Return home */
    lcd_command(hlcd, LCD_RETURNHOME);
    HAL_Delay(2);
    
    return HAL_OK;
}

/**
  * @brief  Initialize LCD with FreeRTOS critical section
  */
HAL_StatusTypeDef LCD_InitSafe(LCD_HandleTypeDef *hlcd, I2C_HandleTypeDef *hi2c, uint8_t address)
{
    HAL_StatusTypeDef status;
    taskENTER_CRITICAL();
    status = LCD_Init(hlcd, hi2c, address);
    taskEXIT_CRITICAL();
    return status;
}

/**
  * @brief  Clear display
  */
void LCD_Clear(LCD_HandleTypeDef *hlcd)
{
    lcd_command(hlcd, LCD_CLEARDISPLAY);
    HAL_Delay(2);  /* Clear command needs 1.52ms */
}

/**
  * @brief  Return cursor to home
  */
void LCD_Home(LCD_HandleTypeDef *hlcd)
{
    lcd_command(hlcd, LCD_RETURNHOME);
    HAL_Delay(2);
}

/**
  * @brief  Set cursor position
  * @param  row: 0 or 1
  * @param  col: 0-15
  */
void LCD_SetCursor(LCD_HandleTypeDef *hlcd, uint8_t row, uint8_t col)
{
    uint8_t row_offsets[] = {0x00, 0x40, 0x14, 0x54};
    if (row > 1) row = 1;
    lcd_command(hlcd, LCD_SETDDRAMADDR | (col + row_offsets[row]));
}

/**
  * @brief  Print string to LCD
  */
void LCD_Print(LCD_HandleTypeDef *hlcd, const char *str)
{
    while (*str)
    {
        lcd_data(hlcd, *str++);
    }
}

/**
  * @brief  Print single character
  */
void LCD_PrintChar(LCD_HandleTypeDef *hlcd, char c)
{
    lcd_data(hlcd, c);
}

/**
  * @brief  Print number
  */
void LCD_PrintNumber(LCD_HandleTypeDef *hlcd, int32_t num, uint8_t width)
{
    char buffer[12];
    if (width > 0)
        snprintf(buffer, sizeof(buffer), "%*d", width, (int)num);
    else
        snprintf(buffer, sizeof(buffer), "%d", (int)num);
    LCD_Print(hlcd, buffer);
}

/**
  * @brief  Turn backlight on
  */
void LCD_BacklightOn(LCD_HandleTypeDef *hlcd)
{
    hlcd->backlight = LCD_BACKLIGHT_ON;
    _backlightval = LCD_BACKLIGHT;
    lcd_write_i2c(hlcd, 0);
}

/**
  * @brief  Turn backlight off
  */
void LCD_BacklightOff(LCD_HandleTypeDef *hlcd)
{
    hlcd->backlight = LCD_BACKLIGHT_OFF;
    _backlightval = LCD_NOBACKLIGHT;
    lcd_write_i2c(hlcd, 0);
}

/**
  * @brief  Turn display on
  */
void LCD_DisplayOn(LCD_HandleTypeDef *hlcd)
{
    lcd_command(hlcd, LCD_DISPLAYCONTROL | LCD_DISPLAYON);
}

/**
  * @brief  Turn display off
  */
void LCD_DisplayOff(LCD_HandleTypeDef *hlcd)
{
    lcd_command(hlcd, LCD_DISPLAYCONTROL | LCD_DISPLAYOFF);
}

/**
  * @brief  Create custom character
  */
void LCD_CreateChar(LCD_HandleTypeDef *hlcd, uint8_t location, const uint8_t *charmap)
{
    location &= 0x07;
    lcd_command(hlcd, LCD_SETCGRAMADDR | (location << 3));
    for (int i = 0; i < 8; i++)
    {
        lcd_data(hlcd, charmap[i]);
    }
    LCD_SetCursor(hlcd, 0, 0);
}
