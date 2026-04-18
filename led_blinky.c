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
#define BUFFER_SAMPLE_COUNT (512U)
// Remember to interleave
#define DMA_BUFFER_U16_COUNT (1024U)
AT_NONCACHEABLE_SECTION_ALIGN_INIT(uint16_t dmaBuf[2][DMA_BUFFER_U16_COUNT], 16);

volatile unsigned int dmaBufReady;

#define TCD_QUEUE_SIZE (1U)
AT_QUICKACCESS_SECTION_DATA_ALIGN(edma_tcd_t tcdMemoryPoolPtr[TCD_QUEUE_SIZE + 1], sizeof(edma_tcd_t));

TaskHandle_t synth_task;
static portTASK_FUNCTION(synth_task_fn, pvParameters);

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

    if (xTaskCreate(blinky_task, "blinky", 256, NULL, tskIDLE_PRIORITY+2, NULL) != pdPASS)
    {
        PRINTF("Task creation failed!.\r\n");
        while (1)
            ;
    }

    if (xTaskCreate(synth_task_fn, "synth", 1024, NULL, tskIDLE_PRIORITY+1, &synth_task) != pdPASS)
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

static portTASK_FUNCTION(synth_task_fn, pvParameters) {
    unsigned int phase = 0;
    uint16_t* outBuf = dmaBuf[0];
    for (;;) {
        unsigned int freq = xTaskGetTickCount() % pdMS_TO_TICKS(1000);
        if ((dmaBufReady & (1 << 0)) == 0) {
            outBuf = dmaBuf[0];
        }
        if ((dmaBufReady & (1 << 1)) == 0) {
            outBuf = dmaBuf[1];
        }
        for (unsigned int smpI = 0; smpI < BUFFER_SAMPLE_COUNT; smpI++) {
            // Remember to interleave
            phase += freq;
            phase %= 1024;
            outBuf[2 * smpI] = phase + 128;
            outBuf[2 * smpI + 1] = 1563 - outBuf[2 * smpI];
        }
        if (outBuf == dmaBuf[0]) {
            dmaBufReady |= (1 << 0);
        }
        if (outBuf == dmaBuf[1]) {
            dmaBufReady |= (1 << 1);
        }
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

static void EDMA_Callback(edma_handle_t *handle, void *param, bool transferDone, uint32_t tcds) {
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
#define QTMR_PRIMARY_SOURCE       (kQTMR_ClockDivide_2)
#define QTMR_CLOCK_SOURCE_DIVIDER (2U)
/* The frequency of the source clock after divided. */
#define QTMR_SOURCE_CLOCK (CLOCK_GetFreq(kCLOCK_IpgClk) / QTMR_CLOCK_SOURCE_DIVIDER)


#if defined(FSL_FEATURE_SOC_DMAMUX_COUNT) && FSL_FEATURE_SOC_DMAMUX_COUNT
    /* DMAMUX init */
    DMAMUX_Init(EXAMPLE_QTMR_DMA_MUX);
    DMAMUX_SetSource(EXAMPLE_QTMR_DMA_MUX, 0, QTMR_EDMA_REQUEST_CAPT_SOURCE);
    DMAMUX_EnableChannel(EXAMPLE_QTMR_DMA_MUX, 0);
#endif

    edma_config_t userConfig;
    EDMA_GetDefaultConfig(&userConfig);

    EDMA_Init(EXAMPLE_QTMR_DMA, &userConfig);
    edma_handle_t g_EDMA_Handle;
    EDMA_CreateHandle(&g_EDMA_Handle, EXAMPLE_QTMR_DMA, 0);
    EDMA_SetCallback(&g_EDMA_Handle, EDMA_Callback, xTaskGetCurrentTaskHandle());
    // FreeRTOS quirk
    NVIC_SetPriority(DMA0_DMA16_IRQn, 3);

    qtmr_config_t qtmrConfig;
    QTMR_GetDefaultConfig(&qtmrConfig);
    qtmrConfig.primarySource = QTMR_PRIMARY_SOURCE;

    // Buzzer is at TMR2 I/O 0
    QTMR_Init(BOARD_QTMR_BASEADDR, BOARD_QTMR_PWM_CHANNEL, &qtmrConfig);
    QTMR_SetupPwm(BOARD_QTMR_BASEADDR, BOARD_QTMR_PWM_CHANNEL, 1000, 50, false, QTMR_SOURCE_CLOCK);
    QTMR_EnableDma(BOARD_QTMR_BASEADDR, BOARD_QTMR_PWM_CHANNEL, kQTMR_ComparatorPreload1DmaEnable);
    QTMR_EnableDma(BOARD_QTMR_BASEADDR, BOARD_QTMR_PWM_CHANNEL, kQTMR_ComparatorPreload2DmaEnable);
    QTMR_StartTimer(BOARD_QTMR_BASEADDR, BOARD_QTMR_PWM_CHANNEL, kQTMR_PriSrcRiseEdge);

    uint16_t* outBuf = dmaBuf[0];

    for (;;)
    {
        if (dmaBufReady & (1 << 0)) {
            outBuf = dmaBuf[0];
        } else if (dmaBufReady & (1 << 1)) {
            outBuf = dmaBuf[1];
        }
        
        // Cannot write 4 bytes at a time. Must do 2 bytes (1 register) only
        // Find a method to do variable duty cycle
        EDMA_ResetChannel(EXAMPLE_QTMR_DMA, 0);
        
        edma_transfer_config_t transferConfig;

        EDMA_PrepareTransfer(&transferConfig, outBuf, 2,
                             (uint16_t *)&BOARD_QTMR_BASEADDR->CHANNEL[BOARD_QTMR_PWM_CHANNEL].CMPLD1, 2, 
                             2, 2048,
                             kEDMA_MemoryToMemory);

        EDMA_TcdSetTransferConfig(tcdMemoryPoolPtr, &transferConfig, NULL);
        EDMA_TcdSetModulo(tcdMemoryPoolPtr, kEDMA_ModuloDisable, kEDMA_Modulo4bytes);
        EDMA_TcdEnableInterrupts(tcdMemoryPoolPtr, kEDMA_MajorInterruptEnable);
        EDMA_TcdEnableAutoStopRequest(tcdMemoryPoolPtr, true);
        EDMA_InstallTCD(EXAMPLE_QTMR_DMA, 0, tcdMemoryPoolPtr);
        EDMA_EnableChannelRequest(EXAMPLE_QTMR_DMA, 0);

        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        // Consume buffer
        if (outBuf == dmaBuf[0]) {
            dmaBufReady &= (~(1 << 0));
        }
        if (outBuf == dmaBuf[1]) {
            dmaBufReady &= (~(1 << 1));
        }

        if (synth_task) {
            xTaskNotifyGive(synth_task);
        }
    }
}
