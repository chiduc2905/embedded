/**
  ******************************************************************************
  * @file           : temp_internal.h
  * @brief          : STM32F103 Internal Temperature Sensor API
  ******************************************************************************
  * @note  Internal sensor accuracy: ±10~15°C (use for trends only)
  ******************************************************************************
  */

#ifndef __TEMP_INTERNAL_H
#define __TEMP_INTERNAL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

/* Calibration Constants (Integer Math) */
#define VREFINT_TYPICAL_MV  1200     /* 1.20V -> 1200mV */
#define V25_TYPICAL_MV      1430     /* 1.43V -> 1430mV */
#define AVG_SLOPE_UV        4300     /* 4.3mV/C -> 4300uV/C */
#define ADC_MAX             4095     /* 12-bit ADC */
#define TEMP_SAMPLES        16       /* Samples */

/* Temperature reading result */
typedef struct {
    uint16_t adcTemp;       /* Raw ADC temp sensor value */
    uint16_t adcVref;       /* Raw ADC Vrefint value */
    uint32_t vref_mv;       /* Calculated Vref (mV) */
    uint32_t vsense_mv;     /* Calculated Vsense (mV) */
    int32_t  tempC_x10;     /* Temperature in deci-degrees (355 = 35.5C) */
} TempReading_t;

/**
  * @brief  Initialize internal temperature sensor
  * @param  hadc: ADC handle (must have TEMPSENSOR and VREFINT channels)
  * @retval HAL_StatusTypeDef
  */
HAL_StatusTypeDef Temp_Init(ADC_HandleTypeDef *hadc);

/**
  * @brief  Read temperature with calibration
  * @param  hadc: ADC handle
  * @param  result: Pointer to store reading result
  * @retval HAL_StatusTypeDef
  */
HAL_StatusTypeDef Temp_Read(ADC_HandleTypeDef *hadc, TempReading_t *result);

#ifdef __cplusplus
}
#endif

#endif /* __TEMP_INTERNAL_H */
