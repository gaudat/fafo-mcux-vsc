/*
 * Copyright 2019 NXP
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "app.h"
// Import our custom pin definitions before EVKB ones
#include "board.h"
#include <fsl_debug_console.h>
#include <FreeRTOS.h>
#include <task.h>
#include <fsl_qtmr.h>

/*******************************************************************************
 * Definitions
 ******************************************************************************/

/*******************************************************************************
 * Prototypes
 ******************************************************************************/
static void blinky_task(void* pvParameters);

/*******************************************************************************
 * Variables
 ******************************************************************************/
/* The PIN status */
volatile bool g_pinSet = false;

/*******************************************************************************
 * Code
 ******************************************************************************/

/*!
 * @brief Main function
 */
int main(void)
{
    /* Board pin init */
    BOARD_InitHardware();

    if (xTaskCreate(blinky_task, "blinky", 256, NULL, tskIDLE_PRIORITY+1, NULL) != pdPASS)
    {
        PRINTF("Task creation failed!.\r\n");
        while (1)
            ;
    }
    /* Start scheduling. */
    vTaskStartScheduler();
    for (;;)
        ;
}

static void blinky_task(void* pvParameters) {
    qtmr_config_t qtmrConfig;

    QTMR_GetDefaultConfig(&qtmrConfig);
    qtmrConfig.primarySource = kQTMR_ClockDivide_128;

    unsigned int srcClock_Hz = BOARD_BOOTCLOCKRUN_IPG_CLK_ROOT / 128;

    // Buzzer is at TMR2 I/O 0
    QTMR_Init(TMR2, kQTMR_Channel_0, &qtmrConfig);
    QTMR_SetupPwm(TMR2, kQTMR_Channel_0, 1000, 50, false, srcClock_Hz);

    for (;;)
    {
        /* Delay 1000 ms */
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (g_pinSet)
        {
            QTMR_StartTimer(TMR2, kQTMR_Channel_0, kQTMR_PriSrcRiseEdge);
            GPIO_PinWrite(EXAMPLE_LED_GPIO, EXAMPLE_LED_GPIO_PIN, 0U);
            g_pinSet = false;
        }
        else
        {
            QTMR_StopTimer(TMR2, kQTMR_Channel_0);
            GPIO_PinWrite(EXAMPLE_LED_GPIO, EXAMPLE_LED_GPIO_PIN, 1U);
            g_pinSet = true;
        }
    }
}
