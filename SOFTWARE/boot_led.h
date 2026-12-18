#pragma once
#include "main.h"

/* LED RVB commune aux deux projets. Anode commune : 0 allume une couleur. */
#define LED_ACTIVE_LOW 1
static inline void Led_Set(unsigned red, unsigned green, unsigned blue)
{
  HAL_GPIO_WritePin(GPIOE, GPIO_PIN_8, (GPIO_PinState)(red ^ LED_ACTIVE_LOW));
  HAL_GPIO_WritePin(GPIOD, GPIO_PIN_4, (GPIO_PinState)(green ^ LED_ACTIVE_LOW));
  HAL_GPIO_WritePin(GPIOD, GPIO_PIN_3, (GPIO_PinState)(blue ^ LED_ACTIVE_LOW));
}

/* Erreur fatale : SysTick en scrutation, sans interruption ni HAL_Delay. */
static inline __attribute__((noreturn)) void Led_Error(void)
{
  __disable_irq();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();
  GPIO_InitTypeDef gpio = {.Mode=GPIO_MODE_OUTPUT_PP, .Pin=GPIO_PIN_3|GPIO_PIN_4};
  HAL_GPIO_Init(GPIOD, &gpio);
  gpio.Pin=GPIO_PIN_8;
  HAL_GPIO_Init(GPIOE, &gpio);
  Led_Set(1,0,0);
  SystemCoreClockUpdate();
  SysTick->CTRL=0;
  SysTick->LOAD=SystemCoreClock/1000U-1U;
  SysTick->VAL=0;
  SysTick->CTRL=SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
  for (;;) {
    for (unsigned ms=0;ms<50;ms++)
      while (!(SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk)) {}
    HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_8);
  }
}
