/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : app_config.h
  * @brief          : Application Configuration & Modes
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __APP_CONFIG_H
#define __APP_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================= */
/*                              OPERATION MODES                              */
/* ========================================================================= */
/* Uncomment ONE of the following to select the Operating Model */
/* ------------------------------------------------------------------------- */
   //#define MODE_MULTI_TASK_PREEMPTIVE   /* (Default) FreeRTOS Preemptive     */
   //#define MODE_MULTI_TASK_COOPERATIVE  /* FreeRTOS Cooperative              */
//#define MODE_SINGLE_TASK_POLLING     /* Super Loop (Polling)              */
#define MODE_SINGLE_TASK_INTERRUPT   /* Foreground-Background (Interrupt) */
/* ========================================================================= */

#ifdef __cplusplus
}
#endif

#endif /* __APP_CONFIG_H */
