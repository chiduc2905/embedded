/**
  ******************************************************************************
  * @file           : lcd_i2c.h
  * @brief          : LCD 1602 I2C (PCF8574) Driver Header
  ******************************************************************************
  * @attention
  *
  * This driver provides functions to control a 16x2 LCD display connected
  * via I2C using PCF8574 I/O expander.
  *
  * Pin mapping (PCF8574 to LCD):
  * - P0: RS (Register Select)
  * - P1: RW (Read/Write) - typically grounded
  * - P2: EN (Enable)
  * - P3: Backlight control
  * - P4-P7: D4-D7 (4-bit data)
  *
  ******************************************************************************
  */

#ifndef __LCD_I2C_H
#define __LCD_I2C_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f1xx_hal.h"
#include <stdint.h>

/* Exported types ------------------------------------------------------------*/

/**
  * @brief LCD Handle Structure
  */
typedef struct {
    I2C_HandleTypeDef *hi2c;    /**< I2C handle pointer */
    uint8_t address;            /**< I2C slave address (7-bit, shifted) */
    uint8_t backlight;          /**< Backlight state */
    uint32_t error_count;       /**< I2C error counter for debugging */
} LCD_HandleTypeDef;

/* Exported constants --------------------------------------------------------*/

/** @defgroup LCD_I2C_Address Default I2C Address (8-bit, already shifted)
  * @note  These addresses are 8-bit format (already left-shifted by 1)
  *        Use these values directly with LCD_Init() / LCD_InitSafe()
  * @{
  */
#define LCD_I2C_ADDR_DEFAULT    0x4E    /**< Default PCF8574 address (0x27 << 1) */
#define LCD_I2C_ADDR_ALT        0x7E    /**< Alternative address PCF8574A (0x3F << 1) */
/**
  * @}
  */

/** @defgroup LCD_Commands LCD Commands
  * @{
  */
#define LCD_CMD_CLEAR           0x01    /**< Clear display */
#define LCD_CMD_HOME            0x02    /**< Return home */
#define LCD_CMD_ENTRY_MODE      0x04    /**< Entry mode set */
#define LCD_CMD_DISPLAY_CTRL    0x08    /**< Display on/off control */
#define LCD_CMD_CURSOR_SHIFT    0x10    /**< Cursor/display shift */
#define LCD_CMD_FUNCTION_SET    0x20    /**< Function set */
#define LCD_CMD_SET_CGRAM       0x40    /**< Set CGRAM address */
#define LCD_CMD_SET_DDRAM       0x80    /**< Set DDRAM address */
/**
  * @}
  */

/** @defgroup LCD_Flags LCD Control Flags
  * @{
  */
#define LCD_FLAG_DISPLAY_ON     0x04    /**< Display on */
#define LCD_FLAG_CURSOR_ON      0x02    /**< Cursor on */
#define LCD_FLAG_BLINK_ON       0x01    /**< Cursor blink on */
#define LCD_FLAG_ENTRY_INC      0x02    /**< Increment cursor */
#define LCD_FLAG_ENTRY_SHIFT    0x01    /**< Shift display */
#define LCD_FLAG_4BIT           0x00    /**< 4-bit interface */
#define LCD_FLAG_2LINE          0x08    /**< 2-line display */
#define LCD_FLAG_5x10           0x04    /**< 5x10 character font */
/**
  * @}
  */

/** @defgroup LCD_Backlight Backlight Control
  * @{
  */
#define LCD_BACKLIGHT_ON        0x08    /**< Backlight on */
#define LCD_BACKLIGHT_OFF       0x00    /**< Backlight off */
/**
  * @}
  */

/** @defgroup LCD_Pins PCF8574 Pin Mapping
  * @{
  */
#define LCD_PIN_RS              0x01    /**< Register Select */
#define LCD_PIN_RW              0x02    /**< Read/Write (not used) */
#define LCD_PIN_EN              0x04    /**< Enable */
/**
  * @}
  */

/* Exported functions prototypes ---------------------------------------------*/

/**
  * @brief  Initialize the LCD
  * @param  hlcd: LCD handle pointer
  * @param  hi2c: I2C handle pointer
  * @param  address: I2C slave address (7-bit, not shifted)
  * @retval HAL_StatusTypeDef: HAL_OK if successful
  * @note   IMPORTANT: When using with FreeRTOS, call this BEFORE osKernelStart()
  *         OR use LCD_InitSafe() which wraps initialization in critical section
  */
HAL_StatusTypeDef LCD_Init(LCD_HandleTypeDef *hlcd, I2C_HandleTypeDef *hi2c, uint8_t address);

/**
  * @brief  Initialize the LCD with RTOS critical section (FreeRTOS safe)
  * @param  hlcd: LCD handle pointer
  * @param  hi2c: I2C handle pointer  
  * @param  address: I2C slave address (7-bit, not shifted)
  * @retval HAL_StatusTypeDef: HAL_OK if successful
  * @note   Use this function if LCD_Init is called AFTER osKernelStart()
  */
HAL_StatusTypeDef LCD_InitSafe(LCD_HandleTypeDef *hlcd, I2C_HandleTypeDef *hi2c, uint8_t address);

/**
  * @brief  Clear the LCD display
  * @param  hlcd: LCD handle pointer
  * @retval None
  */
void LCD_Clear(LCD_HandleTypeDef *hlcd);

/**
  * @brief  Set cursor to home position (0, 0)
  * @param  hlcd: LCD handle pointer
  * @retval None
  */
void LCD_Home(LCD_HandleTypeDef *hlcd);

/**
  * @brief  Set cursor position
  * @param  hlcd: LCD handle pointer
  * @param  row: Row number (0 or 1)
  * @param  col: Column number (0-15)
  * @retval None
  */
void LCD_SetCursor(LCD_HandleTypeDef *hlcd, uint8_t row, uint8_t col);

/**
  * @brief  Print a string to the LCD
  * @param  hlcd: LCD handle pointer
  * @param  str: Null-terminated string to print
  * @retval None
  */
void LCD_Print(LCD_HandleTypeDef *hlcd, const char *str);

/**
  * @brief  Print a single character to the LCD
  * @param  hlcd: LCD handle pointer
  * @param  c: Character to print
  * @retval None
  */
void LCD_PrintChar(LCD_HandleTypeDef *hlcd, char c);

/**
  * @brief  Print formatted number to LCD
  * @param  hlcd: LCD handle pointer
  * @param  num: Number to print
  * @param  width: Minimum field width (0 for no padding)
  * @retval None
  */
void LCD_PrintNumber(LCD_HandleTypeDef *hlcd, int32_t num, uint8_t width);

/**
  * @brief  Turn on the backlight
  * @param  hlcd: LCD handle pointer
  * @retval None
  */
void LCD_BacklightOn(LCD_HandleTypeDef *hlcd);

/**
  * @brief  Turn off the backlight
  * @param  hlcd: LCD handle pointer
  * @retval None
  */
void LCD_BacklightOff(LCD_HandleTypeDef *hlcd);

/**
  * @brief  Turn on the display
  * @param  hlcd: LCD handle pointer
  * @retval None
  */
void LCD_DisplayOn(LCD_HandleTypeDef *hlcd);

/**
  * @brief  Turn off the display
  * @param  hlcd: LCD handle pointer
  * @retval None
  */
void LCD_DisplayOff(LCD_HandleTypeDef *hlcd);

/**
  * @brief  Create custom character
  * @param  hlcd: LCD handle pointer
  * @param  location: Character location (0-7)
  * @param  charmap: 8-byte character pattern
  * @retval None
  */
void LCD_CreateChar(LCD_HandleTypeDef *hlcd, uint8_t location, const uint8_t *charmap);

#ifdef __cplusplus
}
#endif

#endif /* __LCD_I2C_H */
