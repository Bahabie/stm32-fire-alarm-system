/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#include "main.h"

#ifndef SIMULATION_MODE

void HAL_MspInit(void)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();
}

void HAL_ADC_MspInit(ADC_HandleTypeDef *hadc)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    if ((hadc != NULL) && (hadc->Instance == ADC1)) {
        __HAL_RCC_ADC1_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();

        GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
        GPIO_InitStruct.Pull = GPIO_NOPULL;

        GPIO_InitStruct.Pin = SMOKE_ADC_Pin;
        HAL_GPIO_Init(SMOKE_ADC_GPIO_Port, &GPIO_InitStruct);

        GPIO_InitStruct.Pin = TEMP_ADC_Pin;
        HAL_GPIO_Init(TEMP_ADC_GPIO_Port, &GPIO_InitStruct);
    }
}

void HAL_ADC_MspDeInit(ADC_HandleTypeDef *hadc)
{
    if ((hadc != NULL) && (hadc->Instance == ADC1)) {
        __HAL_RCC_ADC1_CLK_DISABLE();
        HAL_GPIO_DeInit(SMOKE_ADC_GPIO_Port, SMOKE_ADC_Pin);
        HAL_GPIO_DeInit(TEMP_ADC_GPIO_Port, TEMP_ADC_Pin);
    }
}

void HAL_TIM_Base_MspInit(TIM_HandleTypeDef *htim_base)
{
    if ((htim_base != NULL) && (htim_base->Instance == TIM2)) {
        __HAL_RCC_TIM2_CLK_ENABLE();
        HAL_NVIC_SetPriority(TIM2_IRQn, 1U, 0U);
        HAL_NVIC_EnableIRQ(TIM2_IRQn);
    }
}

void HAL_TIM_Base_MspDeInit(TIM_HandleTypeDef *htim_base)
{
    if ((htim_base != NULL) && (htim_base->Instance == TIM2)) {
        __HAL_RCC_TIM2_CLK_DISABLE();
        HAL_NVIC_DisableIRQ(TIM2_IRQn);
    }
}

void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    if ((huart != NULL) && (huart->Instance == USART2)) {
        __HAL_RCC_USART2_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();

        GPIO_InitStruct.Pin       = USART2_TX_Pin;
        GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
        GPIO_InitStruct.Pull      = GPIO_NOPULL;
        GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_LOW;
        GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
        HAL_GPIO_Init(USART2_TX_GPIO_Port, &GPIO_InitStruct);
    }
}

void HAL_UART_MspDeInit(UART_HandleTypeDef *huart)
{
    if ((huart != NULL) && (huart->Instance == USART2)) {
        __HAL_RCC_USART2_CLK_DISABLE();
        HAL_GPIO_DeInit(USART2_TX_GPIO_Port, USART2_TX_Pin);
    }
}

#endif /* SIMULATION_MODE */
