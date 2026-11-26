/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#ifndef STM32F4XX_IT_H
#define STM32F4XX_IT_H

void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void SysTick_Handler(void);
void TIM2_IRQHandler(void);
void EXTI15_10_IRQHandler(void);

#endif /* STM32F4XX_IT_H */
