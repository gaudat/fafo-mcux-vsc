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
    // Setup DMA
    
#define EXAMPLE_QTMR_DMA_MUX (DMAMUX)
#define EXAMPLE_QTMR_DMA     (DMA0)
#define BOARD_QTMR_BASEADDR              TMR2
#define BOARD_QTMR_PWM_CHANNEL           kQTMR_Channel_0
#define QTMR_EDMA_REQUEST_CAPT_SOURCE  kDmaRequestMuxQTIMER2Cmpld1Timer0Cmpld2Timer1
#define QTMR_EDMA_REQUEST_CMPLD_SOURCE kDmaRequestMuxQTIMER2Cmpld1Timer0Cmpld2Timer1

/* QTMR Clock source divider for Ipg clock source, the value of two macros below should be aligned. */
#define QTMR_PRIMARY_SOURCE       (kQTMR_ClockDivide_128)
#define QTMR_CLOCK_SOURCE_DIVIDER (128U)
/* The frequency of the source clock after divided. */
#define QTMR_SOURCE_CLOCK (CLOCK_GetFreq(kCLOCK_IpgClk) / QTMR_CLOCK_SOURCE_DIVIDER)


#if defined(FSL_FEATURE_SOC_DMAMUX_COUNT) && FSL_FEATURE_SOC_DMAMUX_COUNT
    /* DMAMUX init */
    DMAMUX_Init(EXAMPLE_QTMR_DMA_MUX);
    DMAMUX_SetSource(EXAMPLE_QTMR_DMA_MUX, 0, QTMR_EDMA_REQUEST_CAPT_SOURCE);
    DMAMUX_EnableChannel(EXAMPLE_QTMR_DMA_MUX, 0);
#endif

    qtmr_config_t qtmrConfig;
    QTMR_GetDefaultConfig(&qtmrConfig);
    qtmrConfig.primarySource = QTMR_PRIMARY_SOURCE;

    // Buzzer is at TMR2 I/O 0
    QTMR_Init(BOARD_QTMR_BASEADDR, BOARD_QTMR_PWM_CHANNEL, &qtmrConfig);
    QTMR_SetupPwm(BOARD_QTMR_BASEADDR, BOARD_QTMR_PWM_CHANNEL, 1000, 50, false, QTMR_SOURCE_CLOCK);

    unsigned int cnt = 0;

    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
        ++cnt;
        cnt %= 9;
        
        // Fill DMA buffer
        for (unsigned int smpI = 0; smpI < 1024; smpI++) {
            dmaBuf[2 * smpI + 1] = (cnt + 1) * 102; // CMPLD2, On time
            dmaBuf[2 * smpI] = 1024 - dmaBuf[2 * smpI + 1]; // CMPLD1, Off time
        }

        TMR2->CHANNEL[0].CMPLD1 = dmaBuf[0];
        TMR2->CHANNEL[0].CMPLD2 = dmaBuf[1];
        QTMR_StartTimer(BOARD_QTMR_BASEADDR, BOARD_QTMR_PWM_CHANNEL, kQTMR_PriSrcRiseEdge);
    }
}
