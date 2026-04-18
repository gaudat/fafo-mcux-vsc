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
#include <fsl_dmamux.h>
#include <fsl_edma.h>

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
AT_NONCACHEABLE_SECTION_ALIGN_INIT(uint16_t dmaBuf[2048], 16);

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

__attribute__((unused)) static void fnDmaCallback(edma_handle_t *handle, void *param, bool transferDone, uint32_t tcds) {
    BaseType_t hptw = pdFALSE;
    if (param) {
        TaskHandle_t th = (TaskHandle_t) param;
        vTaskNotifyGiveFromISR(th, &hptw);
    }
    portYIELD_FROM_ISR(hptw);
}

static void blinky_task(void* pvParameters) {
    for (unsigned int i = 0; i < 1024; i++) {
        dmaBuf[2 * i] = i;
        dmaBuf[2 * i + 1] = 1023 - i;
    }

    qtmr_config_t qtmrConfig;
    QTMR_GetDefaultConfig(&qtmrConfig);
    qtmrConfig.primarySource = kQTMR_ClockDivide_128;

    unsigned int srcClock_Hz = BOARD_BOOTCLOCKRUN_IPG_CLK_ROOT / 128;

    // Buzzer is at TMR2 I/O 0
    QTMR_Init(TMR2, kQTMR_Channel_0, &qtmrConfig);
    QTMR_SetupPwm(TMR2, kQTMR_Channel_0, 128, 50, false, srcClock_Hz);
    QTMR_StartTimer(TMR2, kQTMR_Channel_0, kQTMR_PriSrcRiseEdge);

    for (;;)
    {
        for (unsigned int smpI = 4; smpI < 1020; smpI++) {
            vTaskDelay(1);
            TMR2->CHANNEL[0].CMPLD1 = dmaBuf[2 * smpI];
            TMR2->CHANNEL[0].CMPLD2 = dmaBuf[2 * smpI + 1];
        }
    }
}
