    .syntax unified
    .cpu cortex-m4
    .fpu fpv4-sp-d16
    .thumb

.global g_pfnVectors
.global Default_Handler

.word _sidata
.word _sdata
.word _edata
.word _sbss
.word _ebss

    .section .text.Reset_Handler
    .weak Reset_Handler
    .type Reset_Handler, %function
Reset_Handler:
    ldr r0, =_estack
    mov sp, r0

    /* Copy .data from Flash to SRAM */
    ldr r0, =_sdata
    ldr r1, =_edata
    ldr r2, =_sidata
    movs r3, #0
    b LoopCopyDataInit

CopyDataInit:
    ldr r4, [r2, r3]
    str r4, [r0, r3]
    adds r3, r3, #4

LoopCopyDataInit:
    adds r4, r0, r3
    cmp r4, r1
    bcc CopyDataInit

    /* Zero-fill .bss */
    ldr r2, =_sbss
    ldr r4, =_ebss
    movs r3, #0
    b LoopFillZerobss

FillZerobss:
    str r3, [r2]
    adds r2, r2, #4

LoopFillZerobss:
    cmp r2, r4
    bcc FillZerobss

    bl SystemInit
    bl main
    b .
    .size Reset_Handler, .-Reset_Handler

    .section .text.Default_Handler,"ax",%progbits
Default_Handler:
Infinite_Loop:
    b Infinite_Loop
    .size Default_Handler, .-Default_Handler

    .section .isr_vector,"a",%progbits
    .type g_pfnVectors, %object
g_pfnVectors:
    .word _estack
    .word Reset_Handler
    .word NMI_Handler
    .word HardFault_Handler
    .word MemManage_Handler
    .word BusFault_Handler
    .word UsageFault_Handler
    .word 0
    .word 0
    .word 0
    .word 0
    .word SVC_Handler
    .word DebugMon_Handler
    .word 0
    .word PendSV_Handler
    .word SysTick_Handler

    /* External Interrupts (IRQ 0..84 for STM32F401xC) */
    .word Default_Handler  /* 0: WWDG */
    .word Default_Handler  /* 1: PVD */
    .word Default_Handler  /* 2: TAMP_STAMP */
    .word Default_Handler  /* 3: RTC_WKUP */
    .word Default_Handler  /* 4: FLASH */
    .word Default_Handler  /* 5: RCC */
    .word Default_Handler  /* 6: EXTI0 */
    .word Default_Handler  /* 7: EXTI1 */
    .word Default_Handler  /* 8: EXTI2 */
    .word Default_Handler  /* 9: EXTI3 */
    .word Default_Handler  /* 10: EXTI4 */
    .word Default_Handler  /* 11: DMA1_Stream0 */
    .word Default_Handler  /* 12: DMA1_Stream1 */
    .word Default_Handler  /* 13: DMA1_Stream2 */
    .word Default_Handler  /* 14: DMA1_Stream3 */
    .word Default_Handler  /* 15: DMA1_Stream4 */
    .word Default_Handler  /* 16: DMA1_Stream5 */
    .word Default_Handler  /* 17: DMA1_Stream6 */
    .word Default_Handler  /* 18: ADC */
    .word 0                /* 19: Reserved */
    .word 0                /* 20: Reserved */
    .word 0                /* 21: Reserved */
    .word 0                /* 22: Reserved */
    .word Default_Handler  /* 23: EXTI9_5 */
    .word Default_Handler  /* 24: TIM1_BRK_TIM9 */
    .word Default_Handler  /* 25: TIM1_UP_TIM10 */
    .word Default_Handler  /* 26: TIM1_TRG_COM_TIM11 */
    .word Default_Handler  /* 27: TIM1_CC */
    .word Default_Handler  /* 28: TIM2 */
    .word Default_Handler  /* 29: TIM3 */
    .word TIM4_IRQHandler  /* 30: TIM4 */
    .word Default_Handler  /* 31: I2C1_EV */
    .word Default_Handler  /* 32: I2C1_ER */
    .word Default_Handler  /* 33: I2C2_EV */
    .word Default_Handler  /* 34: I2C2_ER */
    .word Default_Handler  /* 35: SPI1 */
    .word Default_Handler  /* 36: SPI2 */
    .word USART1_IRQHandler /* 37: USART1 */
    .word Default_Handler  /* 38: USART2 */
    .word 0                /* 39: Reserved */
    .word Default_Handler  /* 40: EXTI15_10 */
    .word Default_Handler  /* 41: RTC_Alarm */
    .word Default_Handler  /* 42: OTG_FS_WKUP */
    .word 0                /* 43: Reserved */
    .word 0                /* 44: Reserved */
    .word 0                /* 45: Reserved */
    .word 0                /* 46: Reserved */
    .word Default_Handler  /* 47: DMA1_Stream7 */
    .word 0                /* 48: Reserved */
    .word Default_Handler  /* 49: SDIO */
    .word Default_Handler  /* 50: TIM5 */
    .word Default_Handler  /* 51: SPI3 */
    .word 0                /* 52: Reserved */
    .word 0                /* 53: Reserved */
    .word 0                /* 54: Reserved */
    .word 0                /* 55: Reserved */
    .word Default_Handler  /* 56: DMA2_Stream0 */
    .word Default_Handler  /* 57: DMA2_Stream1 */
    .word Default_Handler  /* 58: DMA2_Stream2 */
    .word Default_Handler  /* 59: DMA2_Stream3 */
    .word Default_Handler  /* 60: DMA2_Stream4 */
    .word 0                /* 61: Reserved */
    .word 0                /* 62: Reserved */
    .word 0                /* 63: Reserved */
    .word 0                /* 64: Reserved */
    .word 0                /* 65: Reserved */
    .word 0                /* 66: Reserved */
    .word Default_Handler  /* 67: OTG_FS */
    .word Default_Handler  /* 68: DMA2_Stream5 */
    .word Default_Handler  /* 69: DMA2_Stream6 */
    .word Default_Handler  /* 70: DMA2_Stream7 */
    .word Default_Handler  /* 71: USART6 */
    .word Default_Handler  /* 72: I2C3_EV */
    .word Default_Handler  /* 73: I2C3_ER */
    .word 0                /* 74: Reserved */
    .word 0                /* 75: Reserved */
    .word 0                /* 76: Reserved */
    .word 0                /* 77: Reserved */
    .word 0                /* 78: Reserved */
    .word 0                /* 79: Reserved */
    .word 0                /* 80: Reserved */
    .word Default_Handler  /* 81: FPU */
    .word 0                /* 82: Reserved */
    .word 0                /* 83: Reserved */
    .word Default_Handler  /* 84: SPI4 */
    .size g_pfnVectors, .-g_pfnVectors

    .weak NMI_Handler
    .thumb_set NMI_Handler, Default_Handler

    .weak HardFault_Handler
    .thumb_set HardFault_Handler, Default_Handler

    .weak MemManage_Handler
    .thumb_set MemManage_Handler, Default_Handler

    .weak BusFault_Handler
    .thumb_set BusFault_Handler, Default_Handler

    .weak UsageFault_Handler
    .thumb_set UsageFault_Handler, Default_Handler

    .weak SVC_Handler
    .thumb_set SVC_Handler, Default_Handler

    .weak DebugMon_Handler
    .thumb_set DebugMon_Handler, Default_Handler

    .weak PendSV_Handler
    .thumb_set PendSV_Handler, Default_Handler

    .weak SysTick_Handler
    .thumb_set SysTick_Handler, Default_Handler

    .weak USART1_IRQHandler
    .thumb_set USART1_IRQHandler, Default_Handler

    .weak TIM4_IRQHandler
    .thumb_set TIM4_IRQHandler, Default_Handler
