/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#include "main.h"
#include "stm32f4xx_it.h"

#ifndef SIMULATION_MODE

extern TIM_HandleTypeDef htim2;

void NMI_Handler(void)
{
    Fault_Trap();
}

void HardFault_Handler(void)
{
    Fault_Trap();
}

void MemManage_Handler(void)
{
    Fault_Trap();
}

void BusFault_Handler(void)
{
    Fault_Trap();
}

void UsageFault_Handler(void)
{
    Fault_Trap();
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

void TIM2_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim2);
}

void EXTI15_10_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(RESET_BTN_Pin);
}

#endif /* SIMULATION_MODE */
