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
struct Synth_NCO {
    unsigned int phase;
    int phase_incr;
};

void Synth_NCO_Run(struct Synth_NCO* const self) {
    self->phase += self->phase_incr;
}

struct Synth_Osc {
    unsigned int phase;
    uint8_t volume;
    int sample;
};

void Synth_Osc_Run(struct Synth_Osc* const self) {
    uint16_t usePhase = self->phase & 0xFFFF;
    usePhase >>= 8;
    // Nominal: Volume 128 = Amplitude 512
    if (usePhase < 0x40) {
        self->sample = 4 * self->volume * usePhase / 0x40;
    } else if (usePhase < 0x80) {
        self->sample = 4 * self->volume * (0x80 - usePhase) / 0x40;
    } else if (usePhase < 0xC0) {
        self->sample = -4 * self->volume * (usePhase - 0x80) / 0x40;
    } else {
        self->sample = (-4 * self->volume) + 4 * self->volume * (usePhase - 0xC0) / 0x40;
    }
}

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
    uint16_t* outBuf = dmaBuf[0];
    struct Synth_NCO nco1;
    struct Synth_Osc osc1;
    osc1.volume = 128;
    struct Synth_NCO nco2;
    struct Synth_Osc osc2;
    osc2.volume = 128;
    for (;;) {
        unsigned int keys = 1;
        
        if (GPIO_PinRead(BOARD_BTN_1_GPIO, BOARD_BTN_1_GPIO_PIN) == 0) {
            keys += 1;
        }
        if (GPIO_PinRead(BOARD_BTN_2_GPIO, BOARD_BTN_2_GPIO_PIN) == 0) {
            keys += 2;
        }
        if (GPIO_PinRead(BOARD_BTN_3_GPIO, BOARD_BTN_3_GPIO_PIN) == 0) {
            keys += 4;
        }
        if (GPIO_PinRead(BOARD_BTN_4_GPIO, BOARD_BTN_4_GPIO_PIN) == 0) {
            keys += 8;
        }
        if (GPIO_PinRead(BOARD_BTN_5_GPIO, BOARD_BTN_5_GPIO_PIN) == 0) {
            keys += 16;
        }

        if ((dmaBufReady & (1 << 0)) == 0) {
            outBuf = dmaBuf[0];
        }
        if ((dmaBufReady & (1 << 1)) == 0) {
            outBuf = dmaBuf[1];
        }

        for (unsigned int smpI = 0; smpI < BUFFER_SAMPLE_COUNT; smpI++) {
            nco1.phase_incr = xTaskGetTickCount() % 2048;
            Synth_NCO_Run(&nco1);
            osc1.phase = nco1.phase;
            Synth_Osc_Run(&osc1);
            nco2.phase_incr = keys * 256 + osc1.sample;
            Synth_NCO_Run(&nco2);
            osc2.phase = nco2.phase;
            Synth_Osc_Run(&osc2);
            int smp = osc2.sample;
            smp += 512;
            if (smp < 0) {
                smp = 0;
            }
            if (smp > 1023) {
                smp = 1023;
            }
            smp += 128;
            // Remember to interleave
            outBuf[2 * smpI] = smp + 128;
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
