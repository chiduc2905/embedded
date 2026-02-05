/**
  ******************************************************************************
  * @file           : temp_internal.c
  * @brief          : STM32F103 Internal Temperature Sensor Implementation
  ******************************************************************************
  * @note  Internal sensor accuracy: ±10~15°C (use for trends only)
  ******************************************************************************
  */

#include "temp_internal.h"
#include "cmsis_os.h"

/* Private variables */
static ADC_HandleTypeDef *_hadc = NULL;

/**
  * @brief  Initialize internal temperature sensor
  * @note   Forces Single Conversion & Single Channel mode for robust polling
  */
HAL_StatusTypeDef Temp_Init(ADC_HandleTypeDef *hadc)
{
    if (hadc == NULL) return HAL_ERROR;
    
    /* CRITICAL: Disable Continuous Mode AND Scan Mode */
    /* We will handle channels manually one by one */
    hadc->Instance->CR2 &= ~ADC_CR2_CONT;
    hadc->Instance->CR1 &= ~ADC_CR1_SCAN;
    
    /* Enable Internal Temp Sensor & Vrefint Path */
    hadc->Instance->CR2 |= ADC_CR2_TSVREFE;
    
    /* Wait for temp sensor to stabilize */
    /* NOTE: Use HAL_Delay, NOT osDelay - must work without FreeRTOS! */
    HAL_Delay(10);
    
    /* Calibrate ADC */
    if (HAL_ADCEx_Calibration_Start(hadc) != HAL_OK) return HAL_ERROR;
    
    return HAL_OK;
}

/**
  * @brief  Helper to switch channel config
  */
static void Temp_SetChannel(ADC_HandleTypeDef *hadc, uint32_t channel)
{
    ADC_ChannelConfTypeDef sConfig = {0};
    sConfig.Channel = channel;
    sConfig.Rank = ADC_REGULAR_RANK_1;
    sConfig.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
    HAL_ADC_ConfigChannel(hadc, &sConfig);
}

/**
  * @brief  Read single value
  */
static uint16_t Temp_DoRead(ADC_HandleTypeDef *hadc)
{
    uint32_t sum = 0;
    for(int i=0; i<TEMP_SAMPLES; i++) {
        HAL_ADC_Start(hadc);
        if(HAL_ADC_PollForConversion(hadc, 50) == HAL_OK) {
            sum += HAL_ADC_GetValue(hadc);
        } else {
            return 0xFFFF; /* Error flag */
        }
        HAL_ADC_Stop(hadc);
    }
    return (uint16_t)(sum / TEMP_SAMPLES);
}

/**
  * @brief  Read temperature (Manual Channel Switching)
  */
HAL_StatusTypeDef Temp_Read(ADC_HandleTypeDef *hadc, TempReading_t *result)
{
    if (hadc == NULL || result == NULL) return HAL_ERROR;
    
    /* 1. Read Vrefint */
    Temp_SetChannel(hadc, ADC_CHANNEL_VREFINT);
    result->adcVref = Temp_DoRead(hadc);
    
    /* 2. Read TempSensor */
    Temp_SetChannel(hadc, ADC_CHANNEL_TEMPSENSOR);
    result->adcTemp = Temp_DoRead(hadc);
    
    /* Calculate actual Vref (mV) */
    if (result->adcVref > 0)
    {
        result->vref_mv = (VREFINT_TYPICAL_MV * ADC_MAX) / result->adcVref;
    }
    else
    {
        result->vref_mv = 3300;
    }
    
    /* Calculate Vsense (mV) */
    result->vsense_mv = (result->adcTemp * result->vref_mv) / ADC_MAX;
    
    /* Calculate Temp */
    int32_t diff_uv = ((int32_t)V25_TYPICAL_MV - (int32_t)result->vsense_mv) * 1000;
    result->tempC_x10 = (diff_uv * 10) / AVG_SLOPE_UV + 250;
    
    return HAL_OK;
}
