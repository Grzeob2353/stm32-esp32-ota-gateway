#ifndef STM32F401_REGS_H
#define STM32F401_REGS_H

#include <stdint.h>

#define __IO volatile

/* Core peripherals */
typedef struct {
    __IO uint32_t CTRL;
    __IO uint32_t LOAD;
    __IO uint32_t VAL;
    __IO uint32_t CALIB;
} SysTick_Type;

typedef struct {
    __IO uint32_t CPUID;
    __IO uint32_t ICSR;
    __IO uint32_t VTOR;
    __IO uint32_t AIRCR;
    __IO uint32_t SCR;
    __IO uint32_t CCR;
    __IO uint8_t  SHP[12];
    __IO uint32_t SHCSR;
    __IO uint32_t CFSR;
    __IO uint32_t HFSR;
    __IO uint32_t DFSR;
    __IO uint32_t MMFAR;
    __IO uint32_t BFAR;
    __IO uint32_t AFSR;
    __IO uint32_t PFR[2];
    __IO uint32_t DFR;
    __IO uint32_t ADR;
    __IO uint32_t MMFR[4];
    __IO uint32_t ISAR[5];
         uint32_t RESERVED0[5];
    __IO uint32_t CPACR;
} SCB_Type;

typedef struct {
    __IO uint32_t ISER[8];
         uint32_t RESERVED0[24];
    __IO uint32_t ICER[8];
         uint32_t RESERVED1[24];
    __IO uint32_t ISPR[8];
         uint32_t RESERVED2[24];
    __IO uint32_t ICPR[8];
} NVIC_Type;

typedef struct {
    __IO uint32_t MEMRMP;
    __IO uint32_t PMC;
    __IO uint32_t EXTICR[4];
         uint32_t RESERVED[2];
    __IO uint32_t CMPCR;
} SYSCFG_TypeDef;

/* STM32F401 peripherals */
typedef struct {
    __IO uint32_t ACR;
    __IO uint32_t KEYR;
    __IO uint32_t OPTKEYR;
    __IO uint32_t SR;
    __IO uint32_t CR;
    __IO uint32_t OPTCR;
} FLASH_TypeDef;

typedef struct {
    __IO uint32_t CR;
    __IO uint32_t PLLCFGR;
    __IO uint32_t CFGR;
    __IO uint32_t CIR;
    __IO uint32_t AHB1RSTR;
    __IO uint32_t AHB2RSTR;
         uint32_t RESERVED0[2];
    __IO uint32_t APB1RSTR;
    __IO uint32_t APB2RSTR;
         uint32_t RESERVED1[2];
    __IO uint32_t AHB1ENR;
    __IO uint32_t AHB2ENR;
         uint32_t RESERVED2[2];
    __IO uint32_t APB1ENR;
    __IO uint32_t APB2ENR;
} RCC_TypeDef;

typedef struct {
    __IO uint32_t MODER;
    __IO uint32_t OTYPER;
    __IO uint32_t OSPEEDR;
    __IO uint32_t PUPDR;
    __IO uint32_t IDR;
    __IO uint32_t ODR;
    __IO uint32_t BSRR;
    __IO uint32_t LCKR;
    __IO uint32_t AFR[2];
} GPIO_TypeDef;

typedef struct {
    __IO uint32_t SR;
    __IO uint32_t DR;
    __IO uint32_t BRR;
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t CR3;
    __IO uint32_t GTPR;
} USART_TypeDef;

typedef struct {
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t SMCR;
    __IO uint32_t DIER;
    __IO uint32_t SR;
    __IO uint32_t EGR;
    __IO uint32_t CCMR1;
    __IO uint32_t CCMR2;
    __IO uint32_t CCER;
    __IO uint32_t CNT;
    __IO uint32_t PSC;
    __IO uint32_t ARR;
         uint32_t RESERVED0;
    __IO uint32_t CCR1;
    __IO uint32_t CCR2;
    __IO uint32_t CCR3;
    __IO uint32_t CCR4;
    __IO uint32_t BDTR;
    __IO uint32_t DCR;
    __IO uint32_t DMAR;
    __IO uint32_t OR;
} TIM_TypeDef;

typedef struct {
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t SR;
    __IO uint32_t DR;
} SPI_TypeDef;

typedef struct {
    __IO uint32_t KR;
    __IO uint32_t PR;
    __IO uint32_t RLR;
    __IO uint32_t SR;
} IWDG_TypeDef;

#define SysTick   ((SysTick_Type *)0xE000E010UL)
#define SCB       ((SCB_Type *)0xE000ED00UL)
#define NVIC      ((NVIC_Type *)0xE000E100UL)

#define FLASH     ((FLASH_TypeDef *)0x40023C00UL)
#define RCC       ((RCC_TypeDef *)0x40023800UL)
#define GPIOA     ((GPIO_TypeDef *)0x40020000UL)
#define GPIOB     ((GPIO_TypeDef *)0x40020400UL)
#define GPIOC     ((GPIO_TypeDef *)0x40020800UL)
#define TIM4      ((TIM_TypeDef *)0x40000800UL)
#define IWDG      ((IWDG_TypeDef *)0x40003000UL)
#define TIM1      ((TIM_TypeDef *)0x40010000UL)
#define USART1    ((USART_TypeDef *)0x40011000UL)
#define SPI1      ((SPI_TypeDef *)0x40013000UL)
#define SYSCFG    ((SYSCFG_TypeDef *)0x40013800UL)

/* FLASH->ACR bits */
#define FLASH_ACR_LATENCY_2WS  (2UL << 0)
#define FLASH_ACR_PRFTEN       (1UL << 8)
#define FLASH_ACR_ICEN         (1UL << 9)
#define FLASH_ACR_DCEN         (1UL << 10)

/* RCC->CR bits */
#define RCC_CR_HSION           (1UL << 0)
#define RCC_CR_HSIRDY          (1UL << 1)
#define RCC_CR_HSEON           (1UL << 16)
#define RCC_CR_HSERDY          (1UL << 17)
#define RCC_CR_PLLON           (1UL << 24)
#define RCC_CR_PLLRDY          (1UL << 25)

/* RCC->PLLCFGR bits */
#define RCC_PLLCFGR_PLLSRC_HSE (1UL << 22)

/* RCC->CFGR bits */
#define RCC_CFGR_SW_MASK       (3UL << 0)
#define RCC_CFGR_SW_PLL        (2UL << 0)
#define RCC_CFGR_SWS_MASK      (3UL << 2)
#define RCC_CFGR_SWS_PLL       (2UL << 2)
#define RCC_CFGR_PPRE1_DIV2    (4UL << 10)

/* RCC->AHB1ENR / APB1ENR / APB2ENR bits */
#define RCC_AHB1ENR_GPIOAEN    (1UL << 0)
#define RCC_AHB1ENR_GPIOBEN    (1UL << 1)
#define RCC_AHB1ENR_GPIOCEN    (1UL << 2)
#define RCC_APB1ENR_TIM4EN     (1UL << 2)
#define RCC_APB2ENR_TIM1EN     (1UL << 0)
#define RCC_APB2ENR_USART1EN   (1UL << 4)
#define RCC_APB2ENR_SPI1EN     (1UL << 12)
#define RCC_APB2ENR_SYSCFGEN   (1UL << 14)

/* STM32F401 System Memory (ROM Bootloader) base address (AN2606) */
#define STM32F401_BOOTLOADER_ADDR 0x1FFF0000UL
#define SCB_AIRCR_SYSRESETREQ     0x05FA0004UL
#define BOOT_MAGIC_VALUE          0xB00710ADUL

extern volatile uint32_t g_boot_magic;

/* USART bits */
#define USART_SR_PE            (1UL << 0)
#define USART_SR_FE            (1UL << 1)
#define USART_SR_NE            (1UL << 2)
#define USART_SR_ORE           (1UL << 3)
#define USART_SR_RXNE          (1UL << 5)
#define USART_SR_TC            (1UL << 6)
#define USART_SR_TXE           (1UL << 7)

#define USART_CR1_RE           (1UL << 2)
#define USART_CR1_TE           (1UL << 3)
#define USART_CR1_RXNEIE       (1UL << 5)
#define USART_CR1_UE           (1UL << 13)

/* SysTick->CTRL bits */
#define SYSTICK_CTRL_ENABLE    (1UL << 0)
#define SYSTICK_CTRL_TICKINT   (1UL << 1)
#define SYSTICK_CTRL_CLKSOURCE (1UL << 2)

/* IRQ numbers */
#define TIM4_IRQn              30U
#define USART1_IRQn            37U

static inline void nvic_enable_irq(uint32_t irqn)
{
    NVIC->ISER[irqn >> 5] = (1UL << (irqn & 0x1FU));
}

#define SYSCLK_HZ              84000000UL
#define APB2_CLK_HZ            84000000UL

void SystemInit(void);

#endif /* STM32F401_REGS_H */
