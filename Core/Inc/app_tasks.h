/**
  ******************************************************************************
  * @file           : app_tasks.h
  * @brief          : Application Interface
  ******************************************************************************
  */

#ifndef __APP_TASKS_H
#define __APP_TASKS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "cmsis_os.h"
#include "lcd_i2c.h"
#include "temp_internal.h"
#include <string.h> /* For strncmp, etc. */

/* ========================================================================== */
/*                               CONSTANTS                                    */
/* ========================================================================== */
#define PULSE_QUEUE_SIZE        4
#define UART_RX_QUEUE_SIZE      16
#define UART_TX_QUEUE_SIZE      4
#define LCD_QUEUE_SIZE          4

#define DEFAULT_PWM_FREQ        200  /* User changed from 1000 */
#define DEFAULT_TEMP_PERIOD     2000 /* 2 seconds */

/* ========================================================================== */
/*                                STRUCTS                                     */
/* ========================================================================== */

typedef struct {
    uint32_t pulseCount;
    uint32_t periodUs;
    uint32_t frequencyHz;
    uint32_t genTargetFreq;
    uint8_t  genEnabled;
} PulseData_t;

typedef struct {
    uint32_t tempSamplingPeriod;
    uint8_t  lcdPage;
    uint8_t  uartReportingEnabled;
    uint8_t  pulseReadEnabled;
    uint8_t  tempEnabled;
} SystemConfig_t;

/* ========================================================================== */
/*                          FUNCTION PROTOTYPES                               */
/* ========================================================================== */

void App_InitQueues(void);
void App_Init(void);

/* Helper Functions (Lightweight replacement for printf) */
void App_SendString(const char* str);
void App_SendVal(const char* label, uint32_t val);
void Mini_Itoa(uint32_t val, char* buf);

/* Task Callbacks */
void Task_Command_Impl(void const *argument);
void Task_Temp_Impl(void const *argument);
void Task_LCD_Impl(void const *argument);
void Task_UART_TX_Impl(void const *argument);

/* Hardware Helpers */
void HW_PulseGen_Init(TIM_HandleTypeDef *htim);
void HW_PulseGen_Enable(uint8_t enable);
void HW_PulseGen_SetFreq(uint32_t freqHz);

/* Single Task Mode Entry Point */
void App_RunSingleTaskLoop(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_TASKS_H */
