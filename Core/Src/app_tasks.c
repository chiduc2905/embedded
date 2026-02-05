/**
  ******************************************************************************
  * @file           : app_tasks.c
  * @brief          : Application Logic
  ******************************************************************************
  */

#include "app_tasks.h"
/* stdarg.h/stdio.h removed for code size optimization */

/* ========================================================================== */
/*                           GLOBAL VARIABLES                                 */
/* ========================================================================== */
/* SCHEDULING NOTE:
 * Tasks are decoupled via Queues.
 * - Pulse Reading: High Priority Hardware ISR (Priority 6) -> UART Queue
 * - Temp Reading: Normal Task -> UART Queue
 * - UART TX: Consumer Task -> Hardware
 * Result: No blocking, no overlaps.
 *
 * ==========================================================================
 * REAL-TIME SCHEDULING PARAMETERS (RMA Model) & RATIONALE
 * ==========================================================================
 * 
 * 1. Task_Command (System Logic & Parser)
 *    - Priority: AboveNormal (High)
 *    - Period (T): 100 ms
 *    - Execution Time (C): ~0.5 ms
 *    - Deadline (D): 100 ms
 *    > RATIONALE: High priority ensures instant user response (<200ms).
 *      T=100ms is optimal for human reaction time without overloading CPU.
 *
 * 2. Task_Temp (Temperature Monitor)
 *    - Priority: Normal (Medium)
 *    - Period (T): 2000 ms
 *    - Execution Time (C): ~5 ms (ADC Poll + Average)
 *    - Deadline (D): 2000 ms
 *    > RATIONALE: Phyiscal temperature changes slowly (Thermal Inertia).
 *      High sampling rate adds no value. T=2s saves significant power/CPU.
 *
 * 3. Task_UART_TX (Output Consumer)
 *    - Priority: Normal (Medium)
 *    - Period (T): Sporadic (Event Driven)
 *    - Execution Time (C): Varies (UART Baud/Buffer)
 *    - Deadline (D): Soft Deadline
 *    > RATIONALE: Decoupling Task. Ensures critical logic tasks never block
 *      waiting for slow hardware I/O.
 *
 * 4. Task_LCD (Display Update)
 *    - Priority: Low (Background)
 *    - Period (T): 500 ms
 *    - Execution Time (C): ~20 ms (I2C blocking)
 *    - Deadline (D): 500 ms
 *    > RATIONALE: I2C is slow. Low priority prevents it from freezing
 *      sensing logic. T=500ms prevents LCD flicker/blur.
 *
 * 5. Interrupt Service Routine (TIM3_IRQ - Pulse Read)
 *    - Priority: 6 (Hardware Highest)
 *    - Period (T): 1/Freq (Variable, e.g., 1ms at 1kHz)
 *    - Execution Time (C): < 10 us (Atomic Capture)
 *    > RATIONALE: Hard Real-time. Must capture hardware timer immediately.
 *      Extremely short C ensures minimal interference with tasks.
 * ==========================================================================
 */

/* External Handles from main.c */
extern UART_HandleTypeDef huart1;
extern TIM_HandleTypeDef htim1; /* PWM Gen */
extern TIM_HandleTypeDef htim3; /* Pulse Read */
extern I2C_HandleTypeDef hi2c1;
extern ADC_HandleTypeDef hadc1;

/* Queue Handles */
osMessageQId uartRxQueueHandle;
osMessageQId pulseDataQueueHandle;
osMessageQId lcdDataQueueHandle; 
osMessageQId uartTxQueueHandle; /* TX Queue for consumer task */

/* From main.c if needed */
extern osMessageQId lcdQueueHandle; 

/* Mutexes */
osMutexId i2cMutexHandle;

/* Internal State */
/* Internal State */
static volatile PulseData_t g_PulseData = {0};
/* Shared configuration exposed to other files if needed, or kept static if accessor loops are in same file */
static SystemConfig_t g_Config = {
    .tempSamplingPeriod = DEFAULT_TEMP_PERIOD,
    .lcdPage = 0,
    .uartReportingEnabled = 1
};
static TempReading_t lastTempReading; 
LCD_HandleTypeDef hlcd;               /* Fixed type definition */

/* Hardware State */
static uint32_t gu32_PulseCount_ISR = 0;
static uint32_t gu32_LastCaptureVal = 0;
static uint32_t gu32_PulsePeriod_ISR = 0;

/* Global Rx Buffer */
static uint8_t g_RxByte;

/* Analysis Report Helper */
void Helper_PrintAnalysis(void)
{
    uint32_t target = g_PulseData.genTargetFreq;
    uint32_t measured = g_PulseData.frequencyHz;
    char buf[16];
    
    /* Compact Format: [ANA] Set:200 Hz | Read:200 Hz | Err:+0.00% */
    App_SendString("\r\n[ANA] Set:");
    Mini_Itoa(target, buf);
    App_SendString(buf);
    
    App_SendString(" Hz | Read:");
    Mini_Itoa(measured, buf);
    App_SendString(buf);
    
    App_SendString(" Hz | Err:");
    if (target > 0) {
        int32_t diff = (int32_t)measured - (int32_t)target;
        int32_t err_bp = (diff * 10000) / (int32_t)target;
        
        if (err_bp < 0) {
            App_SendString("-");
            err_bp = -err_bp;
        } else {
            App_SendString("+");
        }
        Mini_Itoa(err_bp / 100, buf);
        App_SendString(buf);
        App_SendString(".");
        Mini_Itoa(err_bp % 100, buf);
        if ((err_bp%100) < 10) App_SendString("0");
        App_SendString(buf);
        App_SendString("%");
    } else {
        App_SendString("--");
    }
    App_SendString("\r\n");
}


/* ========================================================================== */
/*                             INITIALIZATION                                 */
/* ========================================================================== */

void App_InitQueues(void)
{
    /* UDP Rx Queue */
    osMessageQDef(uartRxQ, UART_RX_QUEUE_SIZE, uint8_t);
    uartRxQueueHandle = osMessageCreate(osMessageQ(uartRxQ), NULL);

    /* UART Tx Queue (512 bytes) - Increased for Analysis Report */
    osMessageQDef(uartTxQ, 512, uint8_t);
    uartTxQueueHandle = osMessageCreate(osMessageQ(uartTxQ), NULL);

    osMessageQDef(pulseDataQ, PULSE_QUEUE_SIZE, PulseData_t);
    pulseDataQueueHandle = osMessageCreate(osMessageQ(pulseDataQ), NULL);
    
    /* Mutex for I2C protection */
    osMutexDef(i2cMutex);
    i2cMutexHandle = osMutexCreate(osMutex(i2cMutex));
}

void App_Init(void)
{
    /* Start Hardware Components */
    /* Init Logic State */
    g_PulseData.genEnabled = 0;
    g_Config.tempEnabled = 1;        /* Default ON */
    g_Config.pulseReadEnabled = 1;   /* Default ON */
    
    /* Need to 'prime' the UART RX interrupt */
    HAL_UART_Receive_IT(&huart1, &g_RxByte, 1);
    
    /* Fix TIM3 Prescaler for 1us resolution (Prevent Overflow at 1kHz) */
    /* 72MHz / (71+1) = 1MHz -> 1 tick = 1us */
    htim3.Instance->PSC = 71; 
    
    /* Initial PWM State: 1kHz, 50% */
    HW_PulseGen_Init(&htim1);
    
    /* Enable MOE (Main Output Enable) for TIM1 (Advanced Timer) */
    __HAL_TIM_MOE_ENABLE(&htim1);
    
    HW_PulseGen_SetFreq(DEFAULT_PWM_FREQ);
    HW_PulseGen_Enable(1); /* Default ON for demo */
    
    /* Start Pulse Reading (Input Capture) */
    /* FreeRTOS Critical Requirement: ISR Priority > configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY (5) */
    /* Set to 6 to allow FreeRTOS API calls (osMessagePut) from ISR */
    HAL_NVIC_SetPriority(TIM3_IRQn, 6, 0); 
    HAL_NVIC_EnableIRQ(TIM3_IRQn);
    HAL_TIM_IC_Start_IT(&htim3, TIM_CHANNEL_1);
}

/* ========================================================================== */
/*                            HELPER FUNCTIONS                                */
/* ========================================================================== */

/**
  * @brief  Simple integer to string (Code Size & Stack Optimization)
  */
void Mini_Itoa(uint32_t val, char* buf) 
{
    char tmp[16];
    int i = 0;
    if (val == 0) {
        buf[0] = '0';
        buf[1] = 0;
        return;
    }
    while (val > 0) {
        tmp[i++] = (val % 10) + '0';
        val /= 10;
    }
    int j = 0;
    while (i > 0) {
        buf[j++] = tmp[--i];
    }
    buf[j] = 0;
}

/**
  * @brief  Direct String Send (Non-blocking Queue Push)
  */
void App_SendString(const char* str)
{
#if defined(MODE_SINGLE_TASK_POLLING) || defined(MODE_SINGLE_TASK_INTERRUPT)
    /* Single-Task: Blocking Transmit */
    HAL_UART_Transmit(&huart1, (uint8_t*)str, strlen(str), 100);
#else
    /* Multi-Task: Push to Queue */
    while (*str) {
        osMessagePut(uartTxQueueHandle, *str++, 0);
    }
#endif
}

/**
  * @brief  Helper to send "Label: Value"
  */
void App_SendVal(const char* label, uint32_t val)
{
    char numBuf[16];
    Mini_Itoa(val, numBuf);
    App_SendString(label);
    App_SendString(numBuf);
}

/* ========================================================================== */
/*                            HARDWARE CONTROL                                */
/* ========================================================================== */

void HW_PulseGen_Init(TIM_HandleTypeDef *htim)
{
    /* Ensure PWM is stopped */
    HAL_TIM_PWM_Stop(htim, TIM_CHANNEL_1);
}

void HW_PulseGen_Enable(uint8_t enable)
{
    if (enable) {
        HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);
        g_PulseData.genEnabled = 1;
    } else {
        HAL_TIM_PWM_Stop(&htim1, TIM_CHANNEL_1);
        g_PulseData.genEnabled = 0;
    }
}

void HW_PulseGen_SetFreq(uint32_t freqHz)
{
    if (freqHz == 0) freqHz = 1;
    if (freqHz > 10000) freqHz = 10000; /* Cap at 10kHz */
    
    /* TIM1 runs on APB2 (72MHz). Prescaler=71 -> 1MHz counter (1us tick) */
    /* Period (ARR) = (1,000,000 / freq) - 1 */
    uint32_t arr = (1000000 / freqHz) - 1;
    
    __HAL_TIM_SET_AUTORELOAD(&htim1, arr);
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, arr / 2); /* 50% Duty */
    
    g_PulseData.genTargetFreq = freqHz;
    g_PulseData.genEnabled = 1; /* Auto enable on set */
}


/* ========================================================================== */
/*                          INTERRUPT CALLBACKS                               */
/* ========================================================================== */

/* Global flag for Analysis Request (from ISR) */
volatile uint8_t g_RequestAnalysis = 0;

/* ========================================================================== */
/*                          SHARED LOGIC FUNCTIONS                            */
/* ========================================================================== */

/**
  * @brief  Central Command Processor (Schedule Agnostic)
  * @param  cmdBuf: Null-terminated string command
  */
void Logic_ProcessCommand(char* cmdBuf)
{
    /* Pulse Generation Commands */
    if (strncmp(cmdBuf, "START", 5) == 0)
    {
        HW_PulseGen_Enable(1);
        App_SendString("\r\n[OK]G=1\r\n");
    }
    else if (strncmp(cmdBuf, "STOP", 4) == 0)
    {
        HW_PulseGen_Enable(0);
        App_SendString("\r\n[OK]G=0\r\n");
    }
    else if (cmdBuf[0] == 'P' && cmdBuf[1] == ' ')
    {
        int freq = 0;
        char *p = cmdBuf + 2;
        while (*p >= '0' && *p <= '9') {
            freq = freq * 10 + (*p - '0');
            p++;
        }
        if (freq > 0) {
           HW_PulseGen_SetFreq((uint32_t)freq);
           App_SendVal("\r\n[OK]F=", freq);
           App_SendString("\r\n");
        }
    }
    
    /* Pulse Reading Commands */
    else if (cmdBuf[0] == 'R')
    {
        if (strncmp(cmdBuf, "R START", 7) == 0) {
            g_Config.pulseReadEnabled = 1;
            HAL_TIM_IC_Start_IT(&htim3, TIM_CHANNEL_1);
            App_SendString("\r\n[OK]R=1\r\n");
        }
        else if (strncmp(cmdBuf, "R STOP", 6) == 0) {
            g_Config.pulseReadEnabled = 0;
            HAL_TIM_IC_Stop_IT(&htim3, TIM_CHANNEL_1);
            /* Ensure LED is OFF when stopped */
            HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET); 
            HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET); 
            App_SendString("\r\n[OK]R=0\r\n");
        }
    }
    
    /* Temperature Commands */
    else if (cmdBuf[0] == 'T')
    {
        if (strncmp(cmdBuf, "T START", 7) == 0) {
            g_Config.tempEnabled = 1;
            App_SendString("\r\n[OK]T=1\r\n");
        }
        else if (strncmp(cmdBuf, "T STOP", 6) == 0) {
            g_Config.tempEnabled = 0;
            App_SendString("\r\n[OK]T=0\r\n");
        }
        else if (strncmp(cmdBuf, "T P", 3) == 0)
        {
            int per = 0;
            char *p = cmdBuf + 3;
            while (*p == ' ') p++;
            while (*p >= '0' && *p <= '9') {
                per = per * 10 + (*p - '0');
                p++;
            }
            if (per > 0) {
                g_Config.tempSamplingPeriod = per;
                App_SendVal("\r\n[OK]P=", per);
                App_SendString("\r\n");
            } else {
                App_SendString("\r\n[ERR]InvVal\r\n");
            }
        }
    }
    
    /* Status Command */
    else if (strcmp(cmdBuf, "STATUS") == 0)
    {
         App_SendVal("\r\nG:", g_PulseData.genEnabled);
         App_SendVal(" F:", g_PulseData.frequencyHz);
         App_SendVal(" R:", g_Config.pulseReadEnabled);
         App_SendVal(" P:", g_PulseData.pulseCount);
         App_SendString("\r\n");
    }
    
    /* Help Command - Minimal */
    else if (strcmp(cmdBuf, "HELP") == 0)
    {
        App_SendString("\r\nCMDS: START, STOP, P <freq>, R START/STOP, T START/STOP, T P <ms>, TEST <sec>, ANALYZE\r\n");
    }
    
    /* TEST Command: Measure pulses for N seconds */
    else if (strncmp(cmdBuf, "TEST", 4) == 0)
    {
        int duration = 0;
        char *p = cmdBuf + 4; 
        while (*p == ' ') p++;
        
        while (*p >= '0' && *p <= '9') {
            duration = duration * 10 + (*p - '0');
            p++;
        }
        
        if (duration > 0) {
            if (!g_PulseData.genEnabled) {
                App_SendString("\r\n[WARN] G=0");
            }
            
            App_SendVal("\r\nTEST (s): ", duration);
            App_SendString("...\r\n");
            
            /* Ensure Reading is ON logic */
            uint8_t wasEnabled = g_Config.pulseReadEnabled;
            if (!wasEnabled) {
                g_Config.pulseReadEnabled = 1;
                HAL_TIM_IC_Start_IT(&htim3, TIM_CHANNEL_1);
                /* Blocking Delay for logic simplicity/safety in this specific test command */
                HAL_Delay(10); 
            }
            
            uint32_t start_count = g_PulseData.pulseCount;
            
            /* DUAL MODE DELAY: Check if we are in RTOS or HAL */
            if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
                osDelay(duration * 1000);
            } else {
                HAL_Delay(duration * 1000);
            }

            uint32_t end_count = g_PulseData.pulseCount;
            
            /* Restore State */
            if (!wasEnabled) {
                g_Config.pulseReadEnabled = 0;
                HAL_TIM_IC_Stop_IT(&htim3, TIM_CHANNEL_1);
            }
            
            uint32_t total = end_count - start_count;
            uint32_t measured_hz = total / duration;
            
            App_SendVal("Pulses: ", total);
            App_SendVal(" | Hz: ", measured_hz);
            App_SendString("\r\n");
        } else {
            App_SendString("\r\nErr: TEST <sec>\r\n");
        }
    }

    /* ANALYZE Command: Professional Accuracy Report */
    else if (strcmp(cmdBuf, "ANALYZE") == 0)
    {
        Helper_PrintAnalysis();
    }

    /* Unknown Command */
    else
    {
        App_SendString("\r\n?\r\n");
    }
}

/**
  * @brief  Shared LCD Update Logic
  */
void Logic_UpdateLCD(void)
{
    /* Minimal LCD Implementation (Direct Global Read) */
    /* API: HAL_StatusTypeDef LCD_Init(LCD_HandleTypeDef *hlcd, I2C_HandleTypeDef *hi2c, uint8_t address); */
    /* LCD Init is called ONCE at startup, not here */
    
    char buf[17]; /* 16 chars + null */

    /* Line 1: Pulse Status */
    LCD_SetCursor(&hlcd, 0, 0);
    if (g_Config.pulseReadEnabled) {
        /* "F:1000 P:xxxxx  " */
        LCD_Print(&hlcd, "F:");
        Mini_Itoa((uint32_t)g_PulseData.frequencyHz, buf);
        LCD_Print(&hlcd, buf);
        
        LCD_Print(&hlcd, " P:");
        Mini_Itoa((uint32_t)g_PulseData.pulseCount, buf);
        LCD_Print(&hlcd, buf);
        LCD_Print(&hlcd, "   "); /* Clear trailing garbage */
    } else {
        LCD_Print(&hlcd, "Pulse: OFF      ");
    }
    
    /* Line 2: Temp Status */
    LCD_SetCursor(&hlcd, 1, 0);
    if (g_Config.tempEnabled) {
        /* "T: 32.5 C       " */
        LCD_Print(&hlcd, "T:");
        Mini_Itoa(lastTempReading.tempC_x10 / 10, buf);
        LCD_Print(&hlcd, buf);
        LCD_Print(&hlcd, ".");
        Mini_Itoa(lastTempReading.tempC_x10 % 10, buf);
        LCD_Print(&hlcd, buf);
        LCD_Print(&hlcd, " C      ");
    } else {
        LCD_Print(&hlcd, "Temp: OFF       ");
    }
}

/**
  * @brief  Shared Temp Update Logic
  */
void Logic_UpdateTemp(void)
{
    /* Initialize ADC/Temp sensor was done in Init */
    
    if (g_Config.tempEnabled)
    {
        Temp_Read(&hadc1, &lastTempReading);
        
        if (lastTempReading.adcTemp == 0xFFFF || lastTempReading.adcVref == 0xFFFF) {
             App_SendString("\r\n[ERR] ADC Poll Timeout\r\n");
        } else if (lastTempReading.adcTemp == 0) {
             App_SendString("\r\n[ERR] ADC Value 0\r\n");
        } else {
            /* Only print Temp */
            App_SendString("T:");
            App_SendVal("", lastTempReading.tempC_x10/10);
            App_SendString(".");
            App_SendVal("", lastTempReading.tempC_x10%10);
            App_SendString("\r\n");
        }
    }
}

/* ... (Existing Callbacks) ... */


/**
  * @brief  Print the Professional Analysis Report
  */
/**
  * @brief  (Removed Replaced Function - now Helper_PrintAnalysis)
  */




/**
  * @brief  TIM3 Input Capture Callback (Hardware Pulse Reading)
  * @note   This ISR determines precise pulse period and increments count
  */
void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM3 && htim->Channel == HAL_TIM_ACTIVE_CHANNEL_1)
    {
        /* Logic: Read Captured Value */
        uint32_t currentVal = HAL_TIM_ReadCapturedValue(htim, TIM_CHANNEL_1);
        uint32_t diff;
        
        /* Calculate period (handle rollover if any) */
        if (currentVal >= gu32_LastCaptureVal) {
            diff = currentVal - gu32_LastCaptureVal;
        } else {
            diff = (0xFFFF - gu32_LastCaptureVal) + currentVal + 1;
        }
        
        gu32_LastCaptureVal = currentVal;
        gu32_PulsePeriod_ISR = diff; /* In microseconds if Prescaler set right */
        gu32_PulseCount_ISR++;
        
        /* Update global variable - No Critical Section in ISR! */
        g_PulseData.pulseCount = gu32_PulseCount_ISR;
        g_PulseData.periodUs = gu32_PulsePeriod_ISR;
        
        if (gu32_PulsePeriod_ISR > 0)
             g_PulseData.frequencyHz = 1000000 / gu32_PulsePeriod_ISR;
        else g_PulseData.frequencyHz = 0;
        
        /* VISUAL: Toggle LED every 50 pulses */
        static uint8_t led_div = 0;
        led_div++;
        if (led_div >= 50) {
            led_div = 0;
            HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
        }

        /* USER REQ: Report Analysis depending on Frequency */
        /* If F=200Hz, report every 200 pulses. If F=1kHz, every 1000. */
        /* To be safe, fallback to 200 if target is 0 */
        uint32_t interval = g_PulseData.genTargetFreq;
        if (interval == 0) interval = 200;
        
        if (gu32_PulseCount_ISR > 0 && (gu32_PulseCount_ISR % interval == 0)) {
            /* Set Flag: Do NOT print in ISR */
            g_RequestAnalysis = 1;
        }
    }
}
 
/**
  * @brief  UART Rx Callback
  */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        /* Re-arm Interrupt FIRST */
        HAL_UART_Receive_IT(huart, &g_RxByte, 1);

#if defined(MODE_SINGLE_TASK_POLLING) || defined(MODE_SINGLE_TASK_INTERRUPT)
        /* Single Task - Use ring buffer */
        extern void SingleTask_FeedChar(uint8_t c);
        SingleTask_FeedChar(g_RxByte);
#else
        /* Multi Task - Use FreeRTOS Queue */
        osMessagePut(uartRxQueueHandle, g_RxByte, 0);
#endif
    }
}


/* Single Task Input Feeder */
static uint8_t g_ST_RxBuffer[64];
static volatile uint8_t g_ST_RxHead = 0;
static volatile uint8_t g_ST_RxTail = 0;

void SingleTask_FeedChar(uint8_t c) {
    uint8_t next = (g_ST_RxHead + 1) % 64;
    if (next != g_ST_RxTail) {
        g_ST_RxBuffer[g_ST_RxHead] = c;
        g_ST_RxHead = next;
    }
}

int SingleTask_GetChar(uint8_t *c) {
    if (g_ST_RxHead == g_ST_RxTail) return 0;
    *c = g_ST_RxBuffer[g_ST_RxTail];
    g_ST_RxTail = (g_ST_RxTail + 1) % 64;
    return 1;
}

/* Update Single Task Loop to use GetChar */
void App_RunSingleTaskLoop_Updated(void) {
     /* ... Only implementing the Input processing part inside the loop ... */
     /* (Self-Note: The previous chunk defined App_RunSingleTaskLoop, but missed the UART reading logic.
        I will inject the UART reading logic now into the previously defined function via a clever update 
        or just assume I'll fix it in next pass?
        Wait, I can just put the RingBuffer helper globally above. 
        And I need to update App_RunSingleTaskLoop body to use SingleTask_GetChar.
     */
}

/* ========================================================================== */
/*                           TASK IMPLEMENTATIONS                             */
/* ========================================================================== */

/**
  * @brief  Task_Command: System Logic & Parser
  * @prio   AboveNormal
  */
void Task_Command_Impl(void const *argument)
{
    osEvent event;
    uint8_t rxChar;
    static char cmdBuf[32];
    static uint8_t cmdIdx = 0;

    /* Re-arm UART RX (Just in case Init didn't catch it or for safety) */
    HAL_UART_Receive_IT(&huart1, &g_RxByte, 1);
    
    App_SendString("\r\n[RDY]\r\n");

    for (;;)
    {
        /* Check Analysis Flag (Async request from ISR) */
        if (g_RequestAnalysis) {
            Helper_PrintAnalysis(); /* Renamed */
            g_RequestAnalysis = 0;
        }

        /* Wait for UART Character */
        event = osMessageGet(uartRxQueueHandle, 100); /* 100ms timeout to allow periodic checks */
        
        if (event.status == osEventMessage)
        {
            rxChar = (uint8_t)event.value.v;
            
            /* Convert to Uppercase for easier matching */
            if (rxChar >= 'a' && rxChar <= 'z') {
                rxChar -= 32;
            }

            /* Echo back via Queue */
            osMessagePut(uartTxQueueHandle, rxChar, 0);
            
            /* Line assembly */
            if (rxChar == '\r' || rxChar == '\n')
            {
                if (cmdIdx > 0)
                {
                    cmdBuf[cmdIdx] = 0; /* Null terminate */
                    
                    /* CALL SHARED LOGIC */
                    Logic_ProcessCommand(cmdBuf);
                    
                }
                cmdIdx = 0;
            }
            else
            {
                if (cmdIdx < sizeof(cmdBuf) - 1)
                    cmdBuf[cmdIdx++] = rxChar;
            }
        }
    }
}

/**
  * @brief  Task_UART_TX: Transmission Consumer
  * @note   Takes chars from Queue and Transmits them.
  *         This satisfies strict multitasking separation.
  */
void Task_UART_TX_Impl(void const *argument)
{
    osEvent event;
    uint8_t txBuf[32]; /* Batch buffer */
    uint8_t count;
    
    for(;;)
    {
        /* Wait for at least one char */
        event = osMessageGet(uartTxQueueHandle, osWaitForever);
        
        if (event.status == osEventMessage)
        {
            txBuf[0] = (uint8_t)event.value.v;
            count = 1;
            
            /* Try to fetch more to fill batch (non-blocking) */
            while (count < sizeof(txBuf))
            {
                event = osMessageGet(uartTxQueueHandle, 0);
                if (event.status == osEventMessage) {
                    txBuf[count++] = (uint8_t)event.value.v;
                } else {
                    break; /* Queue empty */
                }
            }
            
            /* Transmit Batch */
            HAL_UART_Transmit(&huart1, txBuf, count, 100);
        }
    }
}

/**
  * @brief  Task_Temp: Background Monitoring
  */
void Task_Temp_Impl(void const *argument)
{
    /* Initialize ADC/Temp sensor */
    if (Temp_Init(&hadc1) != HAL_OK) {
        App_SendString("\r\nErr:TempInit\r\n");
    } else {
        App_SendString("\r\n[SYS] T_Task\r\n");
    }
    
    for (;;)
    {
        if (g_Config.tempEnabled)
        {
            if (lastTempReading.adcTemp == 0xFFFF || lastTempReading.adcVref == 0xFFFF) {
                 App_SendString("\r\n[ERR] ADC Poll Timeout\r\n"); /* Keep safety check here or move to Logic? Logic is better */
            } else {
                /* Logic_UpdateTemp already calls Temp_Read, so we should just call Logic_UpdateTemp? 
                   Wait, Logic_UpdateTemp DOES Temp_Read AND Print. 
                   The existing Task had loop structure. 
                   Let's Replace the WHOLE body with Logic_UpdateTemp() call. 
                */
            }
            Logic_UpdateTemp(); /* Replaces the Read & Print logic */
            
            osDelay(g_Config.tempSamplingPeriod);
        }
        else
        {
            osDelay(500); /* Sleep when disabled */
        }
    }
}

/**
  * @brief  Task_LCD: Display updates
  */
void Task_LCD_Impl(void const *argument)
{
    /* Minimal LCD Implementation (Direct Global Read) */
    /* API: HAL_StatusTypeDef LCD_Init(LCD_HandleTypeDef *hlcd, I2C_HandleTypeDef *hi2c, uint8_t address); */
    LCD_Init(&hlcd, &hi2c1, 0x4E); /* Check if 0x4E or 0x27. 0x4E is common for PCF8574T */
    
    LCD_BacklightOn(&hlcd);
    LCD_Clear(&hlcd);
    
    char buf[17]; /* 16 chars + null */
    
    for(;;)
    {
        /* Update Rate: 500ms */
        
        /* Line 1 & Line 2 Logic has been moved to Logic_UpdateLCD() */
        Logic_UpdateLCD();
        
        osDelay(500);
    }
}

/* ========================================================================== */
/*                        SINGLE-TASK IMPLEMENTATION                          */
/* ========================================================================== */
void App_RunSingleTaskLoop(void)
{
    /* DEBUG: Blink LED to show we got here */
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET); /* LED ON */
    HAL_Delay(100);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);   /* LED OFF */
    
    /* DEBUG: Direct UART send to bypass App_SendString */
    const char* dbg1 = "\r\n[DBG] ST Entry\r\n";
    HAL_UART_Transmit(&huart1, (uint8_t*)dbg1, strlen(dbg1), 100);
    
    /* 1. Temp Init */
    const char* dbg2 = "[DBG] TempInit...\r\n";
    HAL_UART_Transmit(&huart1, (uint8_t*)dbg2, strlen(dbg2), 100);
    if (Temp_Init(&hadc1) != HAL_OK) {
        const char* err = "[ERR] TempInit\r\n";
        HAL_UART_Transmit(&huart1, (uint8_t*)err, strlen(err), 100);
    }
    
    /* 2. LCD Init */
    const char* dbg3 = "[DBG] LCDInit...\r\n";
    HAL_UART_Transmit(&huart1, (uint8_t*)dbg3, strlen(dbg3), 100);
    LCD_Init(&hlcd, &hi2c1, 0x4E); 
    LCD_BacklightOn(&hlcd);
    LCD_Clear(&hlcd);
    
    const char* dbg4 = "[DBG] UART RX...\r\n";
    HAL_UART_Transmit(&huart1, (uint8_t*)dbg4, strlen(dbg4), 100);
    
    /* 3. UART RX Init - CRITICAL for Single Task! */
    HAL_UART_Receive_IT(&huart1, &g_RxByte, 1);
    
    /* 4. Logic State */
    uint32_t lastTempTick = 0;
    uint32_t lastLCDTick = 0;
    
    /* Command Buffer State */
    static char cmdBuf[32];
    static uint8_t cmdIdx = 0;
    
    const char* dbg5 = "[DBG] Loop Start\r\n";
    HAL_UART_Transmit(&huart1, (uint8_t*)dbg5, strlen(dbg5), 100);
    
    for (;;)
    {
        uint32_t now = HAL_GetTick();
        
        /* ------------------------------------------------------------------ */
        /* 1. UART COMMAND POLL (Replaces Task_Command / Queue)               */
        /* ------------------------------------------------------------------ */
        uint8_t rxChar;
        extern int SingleTask_GetChar(uint8_t *c);
        
        while (SingleTask_GetChar(&rxChar)) 
        {
             /* Echo back the character */
             HAL_UART_Transmit(&huart1, &rxChar, 1, 10);
             
             if (rxChar == '\r' || rxChar == '\n')
             {
                 if (cmdIdx > 0)
                 {
                     cmdBuf[cmdIdx] = 0;
                     Logic_ProcessCommand(cmdBuf);
                 }
                 cmdIdx = 0;
             }
             else
             {
                 if (cmdIdx < sizeof(cmdBuf) - 1)
                     cmdBuf[cmdIdx++] = rxChar;
             }
        }
        
        /* Check Analysis Flag */
        if (g_RequestAnalysis) {
            Helper_PrintAnalysis();
            g_RequestAnalysis = 0;
        }
        
        /* ------------------------------------------------------------------ */
        /* 2. TEMP POLL (Replaces Task_Temp)                                  */
        /* ------------------------------------------------------------------ */
        if (now - lastTempTick >= g_Config.tempSamplingPeriod)
        {
            Logic_UpdateTemp();
            lastTempTick = now;
        }
        
        /* ------------------------------------------------------------------ */
        /* 3. LCD UPDATE (Replaces Task_LCD)                                  */
        /* ------------------------------------------------------------------ */
        if (now - lastLCDTick >= 500)
        {
            Logic_UpdateLCD();
            lastLCDTick = now;
        }
    }
}
