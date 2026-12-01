#include "iwdg.h"
#include "stm32f401.h"

void iwdg_init(void)
{
    /* Enable write access to PR and RLR */
    IWDG->KR = 0x5555UL;

    /* LSI (~32 kHz) / 64 = 500 Hz -> RLR = 1000 => ~2.0 s timeout */
    IWDG->PR  = 4UL;
    IWDG->RLR = 1000UL;

    uint32_t timeout = 100000UL;
    while ((IWDG->SR != 0UL) && (timeout-- > 0UL)) {
    }

    IWDG->KR = 0xAAAAUL;
    IWDG->KR = 0xCCCCUL;
}

void iwdg_kick(void)
{
    IWDG->KR = 0xAAAAUL;
}
