#include "stm32f401.h"

volatile uint32_t g_boot_magic __attribute__((section(".noinit")));

void SystemInit(void)
{
    /* Early clean jump to ROM bootloader before PLL or IWDG is initialized */
    if (g_boot_magic == BOOT_MAGIC_VALUE) {
        g_boot_magic = 0UL;
        RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
        SYSCFG->MEMRMP = 0x01UL;
        SCB->VTOR = STM32F401_BOOTLOADER_ADDR;
        __asm volatile ("dsb");
        __asm volatile ("isb");

        uint32_t boot_sp = *(volatile uint32_t *)(STM32F401_BOOTLOADER_ADDR + 0UL);
        uint32_t boot_pc = *(volatile uint32_t *)(STM32F401_BOOTLOADER_ADDR + 4UL);
        __asm volatile ("msr msp, %0" : : "r" (boot_sp) : "memory");
        ((void (*)(void))boot_pc)();
    }

    /* Enable FPU (CP10 and CP11 full access) */
    SCB->CPACR |= (0xFUL << 20);
    __asm volatile ("dsb");
    __asm volatile ("isb");

    /* Try to start 25 MHz HSE (WeAct Black Pill crystal).
     * Fallback to 16 MHz HSI if HSE doesn't stabilize. */
    RCC->CR |= RCC_CR_HSEON;
    uint32_t timeout = 200000UL;
    while (((RCC->CR & RCC_CR_HSERDY) == 0UL) && (timeout-- > 0UL)) {
    }

    uint32_t pllm;
    uint32_t pllsrc;
    if ((RCC->CR & RCC_CR_HSERDY) != 0UL) {
        /* 25 MHz / 25 = 1 MHz VCO input -> *336 = 336 MHz -> /4 = 84 MHz SYSCLK, /7 = 48 MHz USB */
        pllm = 25UL;
        pllsrc = RCC_PLLCFGR_PLLSRC_HSE;
    } else {
        /* 16 MHz HSI / 16 = 1 MHz VCO input -> *336 = 336 MHz -> /4 = 84 MHz SYSCLK */
        RCC->CR |= RCC_CR_HSION;
        while ((RCC->CR & RCC_CR_HSIRDY) == 0UL) {
        }
        pllm = 16UL;
        pllsrc = 0UL;
    }

    /* Configure Flash: 2 wait states for 84 MHz @ 3.3V + prefetch/caches */
    FLASH->ACR = FLASH_ACR_LATENCY_2WS | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;

    /* Configure PLL: PLLM, PLLN=336, PLLP=4 (bits=1), PLLQ=7 */
    RCC->PLLCFGR = (pllm << 0) | (336UL << 6) | (1UL << 16) | pllsrc | (7UL << 24);

    /* APB1 prescaler = /2 (42 MHz max), APB2 = /1 (84 MHz), AHB = /1 (84 MHz) */
    RCC->CFGR = RCC_CFGR_PPRE1_DIV2;

    /* Enable PLL and wait for lock */
    RCC->CR |= RCC_CR_PLLON;
    while ((RCC->CR & RCC_CR_PLLRDY) == 0UL) {
    }

    /* Switch SYSCLK to PLL */
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW_MASK) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS_MASK) != RCC_CFGR_SWS_PLL) {
    }
}
