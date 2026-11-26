/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#include "main.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SIMULATION_MODE

ADC_HandleTypeDef  hadc1;
TIM_HandleTypeDef  htim2;
UART_HandleTypeDef huart2;

static fire_alarm_ctx_t g_fire_ctx;
static uint32_t         g_elapsed_sec = 0U;

static volatile uint8_t  g_timer_1s_flag   = 0U;
static volatile uint8_t  g_reset_btn_flag  = 0U;
static volatile uint8_t  g_reset_irq_muted = 0U;
static volatile uint32_t g_last_reset_tick = (uint32_t)(0U - RESET_DEBOUNCE_MS);

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_ADC1_Init(void);
static void MX_TIM2_Init(void);
static void MX_USART2_UART_Init(void);

static bool ADC_ReadChannel(uint32_t channel, uint16_t *out_value);
static void Sensors_Read(fire_sensor_input_t *input);
static void Outputs_Apply(const fire_outputs_t *outputs);
static void UART_SendBytes(const uint8_t *data, size_t len);
static void UART_SendTextWithCrlf(const char *text, char *buf, size_t max_payload);

#define UART_SEND_LITERAL(lit) UART_SendBytes((const uint8_t *)(lit), sizeof(lit) - 1U)

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    HAL_NVIC_SetPriority(SysTick_IRQn, 0U, 0U);

    MX_GPIO_Init();
    MX_ADC1_Init();
    MX_TIM2_Init();
    MX_USART2_UART_Init();

    fire_alarm_init(&g_fire_ctx);
    Outputs_Apply(&g_fire_ctx.outputs);

    __HAL_GPIO_EXTI_CLEAR_IT(RESET_BTN_Pin);
    HAL_NVIC_ClearPendingIRQ(RESET_BTN_EXTI_IRQn);
    HAL_NVIC_EnableIRQ(RESET_BTN_EXTI_IRQn);

    UART_SEND_LITERAL("[INFO] STM32 Fire Alarm Control System initialized.\r\n");

    __HAL_TIM_CLEAR_FLAG(&htim2, TIM_FLAG_UPDATE);
    if (HAL_TIM_Base_Start_IT(&htim2) != HAL_OK) {
        Error_Handler();
    }

    char tx_buf[TELEMETRY_BUF_SIZE + 2U];

    while (1) {
        if ((g_reset_irq_muted != 0U) &&
            ((uint32_t)(HAL_GetTick() - g_last_reset_tick) >= RESET_DEBOUNCE_MS)) {
            g_reset_irq_muted = 0U;
            __HAL_GPIO_EXTI_CLEAR_IT(RESET_BTN_Pin);
            HAL_NVIC_ClearPendingIRQ(RESET_BTN_EXTI_IRQn);
            HAL_NVIC_EnableIRQ(RESET_BTN_EXTI_IRQn);
        }

        if (g_reset_btn_flag != 0U) {
            __disable_irq();
            g_reset_btn_flag = 0U;
            __enable_irq();

            if (g_fire_ctx.state == FIRE_STATE_ALARM) {
                fire_sensor_input_t fresh_input;
                Sensors_Read(&fresh_input);

                fire_reset_result_t res = fire_alarm_try_reset(&g_fire_ctx, &fresh_input);
                Outputs_Apply(&g_fire_ctx.outputs);

                const char *event_msg = fire_alarm_reset_event_to_str(res);
                if (event_msg != NULL) {
                    UART_SendTextWithCrlf(event_msg, tx_buf, TELEMETRY_BUF_SIZE);
                }
            }
        }

        if (g_timer_1s_flag != 0U) {
            __disable_irq();
            g_timer_1s_flag = 0U;
            __enable_irq();

            fire_sensor_input_t sample;
            Sensors_Read(&sample);

            (void)fire_alarm_process_sample(&g_fire_ctx, &sample);
            Outputs_Apply(&g_fire_ctx.outputs);

            int len = fire_alarm_format_telemetry(&g_fire_ctx,
                                                  g_elapsed_sec,
                                                  tx_buf,
                                                  TELEMETRY_BUF_SIZE);
            if ((len > 0) && ((size_t)len < TELEMETRY_BUF_SIZE)) {
                tx_buf[len++] = '\r';
                tx_buf[len++] = '\n';
                UART_SendBytes((const uint8_t *)tx_buf, (size_t)len);
            }

            g_elapsed_sec++;
        }

        /* Sleep until next IRQ (TIM2, EXTI, or SysTick) when no flags are pending. */
        __disable_irq();
        if ((g_reset_btn_flag == 0U) && (g_timer_1s_flag == 0U)) {
            __DSB();
            __WFI();
        }
        __enable_irq();
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if ((htim != NULL) && (htim->Instance == TIM2)) {
        g_timer_1s_flag = 1U;
    }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == RESET_BTN_Pin) {
        uint32_t now = HAL_GetTick();
        if ((uint32_t)(now - g_last_reset_tick) >= RESET_DEBOUNCE_MS) {
            g_last_reset_tick = now;
            g_reset_btn_flag  = 1U;
            g_reset_irq_muted = 1U;
            HAL_NVIC_DisableIRQ(RESET_BTN_EXTI_IRQn);
        }
    }
}

static bool ADC_ReadChannel(uint32_t channel, uint16_t *out_value)
{
    if (out_value == NULL) {
        return false;
    }

    ADC_ChannelConfTypeDef sConfig = {0};

    sConfig.Channel      = channel;
    sConfig.Rank         = 1U;
    sConfig.SamplingTime = ADC_SAMPLETIME_84CYCLES;

    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        return false;
    }

    if (HAL_ADC_Start(&hadc1) != HAL_OK) {
        return false;
    }

    bool ok = false;
    if (HAL_ADC_PollForConversion(&hadc1, ADC_POLL_TIMEOUT_MS) == HAL_OK) {
        *out_value = (uint16_t)HAL_ADC_GetValue(&hadc1);
        ok         = true;
    }

    if (HAL_ADC_Stop(&hadc1) != HAL_OK) {
        ok = false;
        (void)HAL_ADC_DeInit(&hadc1);
        (void)HAL_ADC_Init(&hadc1);
    }

    return ok;
}

static void Sensors_Read(fire_sensor_input_t *input)
{
    if (input == NULL) {
        return;
    }

    uint16_t smoke_raw = 0U;
    uint16_t temp_raw  = 0U;

    bool smoke_ok = ADC_ReadChannel(SMOKE_ADC_CHANNEL, &smoke_raw);
    bool temp_ok  = ADC_ReadChannel(TEMP_ADC_CHANNEL, &temp_raw);

    input->smoke_adc   = smoke_raw;
    input->temp_adc    = temp_raw;
    input->adc_read_ok = (smoke_ok && temp_ok);
}

static void Outputs_Apply(const fire_outputs_t *outputs)
{
    if (outputs == NULL) {
        return;
    }

    HAL_GPIO_WritePin(ALARM_LED_GPIO_Port,
                      ALARM_LED_Pin,
                      outputs->alarm_led_on ? GPIO_PIN_SET : GPIO_PIN_RESET);

    HAL_GPIO_WritePin(BUZZER_GPIO_Port,
                      BUZZER_Pin,
                      outputs->buzzer_on ? GPIO_PIN_SET : GPIO_PIN_RESET);

    HAL_GPIO_WritePin(FAULT_LED_GPIO_Port,
                      FAULT_LED_Pin,
                      outputs->fault_led_on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void UART_SendBytes(const uint8_t *data, size_t len)
{
    if ((data == NULL) || (len == 0U) || (len > (TELEMETRY_BUF_SIZE + 2U))) {
        return;
    }

    if (HAL_UART_Transmit(&huart2,
                          (uint8_t *)data,
                          (uint16_t)len,
                          UART_TX_TIMEOUT_MS) != HAL_OK) {
        (void)HAL_UART_AbortTransmit(&huart2);
    }
}

static void UART_SendTextWithCrlf(const char *text, char *buf, size_t max_payload)
{
    if ((text == NULL) || (buf == NULL) || (max_payload == 0U)) {
        return;
    }

    size_t len = 0U;
    while ((len < max_payload) && (text[len] != '\0')) {
        buf[len] = text[len];
        len++;
    }

    buf[len++] = '\r';
    buf[len++] = '\n';
    UART_SendBytes((const uint8_t *)buf, len);
}

/*
 * Configures SYSCLK = 84 MHz from internal 16 MHz HSI so the clock tree works
 * identically across STM32F407 and STM32F446 boards regardless of HSE crystal:
 *   PLLM = 16, PLLN = 336, PLLP = 4 => SYSCLK = 84 MHz
 *   AHB  = 84 MHz (/1)
 *   APB1 = 42 MHz (/2) => TIM2 timer clock = 2 * APB1 = 84 MHz
 *   APB2 = 84 MHz (/1)
 */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource       = RCC_PLLSOURCE_HSI;
    RCC_OscInitStruct.PLL.PLLM            = 16U;
    RCC_OscInitStruct.PLL.PLLN            = 336U;
    RCC_OscInitStruct.PLL.PLLP            = RCC_PLLP_DIV4;
    RCC_OscInitStruct.PLL.PLLQ            = 7U;
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
        Error_Handler();
    }

    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                       RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_GPIO_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    /* Drive outputs LOW before enabling push-pull drivers to avoid startup glitches. */
    HAL_GPIO_WritePin(ALARM_LED_GPIO_Port, ALARM_LED_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BUZZER_GPIO_Port, BUZZER_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(FAULT_LED_GPIO_Port, FAULT_LED_Pin, GPIO_PIN_RESET);

    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

    GPIO_InitStruct.Pin = ALARM_LED_Pin;
    HAL_GPIO_Init(ALARM_LED_GPIO_Port, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = BUZZER_Pin;
    HAL_GPIO_Init(BUZZER_GPIO_Port, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = FAULT_LED_Pin;
    HAL_GPIO_Init(FAULT_LED_GPIO_Port, &GPIO_InitStruct);

    GPIO_InitStruct.Pin  = RESET_BTN_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(RESET_BTN_GPIO_Port, &GPIO_InitStruct);

    HAL_NVIC_SetPriority(RESET_BTN_EXTI_IRQn, 2U, 0U);
}

static void MX_ADC1_Init(void)
{
    hadc1.Instance                   = ADC1;
    hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV4; /* 84 MHz / 4 = 21 MHz */
    hadc1.Init.Resolution            = ADC_RESOLUTION_12B;
    hadc1.Init.ScanConvMode          = DISABLE;
    hadc1.Init.ContinuousConvMode    = DISABLE;
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc1.Init.ExternalTrigConv      = ADC_SOFTWARE_START;
    hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    hadc1.Init.NbrOfConversion       = 1U;
    hadc1.Init.DMAContinuousRequests = DISABLE;
    hadc1.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;

    if (HAL_ADC_Init(&hadc1) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_TIM2_Init(void)
{
    TIM_ClockConfigTypeDef  sClockSourceConfig = {0};
    TIM_MasterConfigTypeDef sMasterConfig      = {0};

    htim2.Instance               = TIM2;
    htim2.Init.Prescaler         = TIM2_PRESCALER;
    htim2.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim2.Init.Period            = TIM2_PERIOD;
    htim2.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    if (HAL_TIM_Base_Init(&htim2) != HAL_OK) {
        Error_Handler();
    }

    sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
    if (HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig) != HAL_OK) {
        Error_Handler();
    }

    sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
    sMasterConfig.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
    if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_USART2_UART_Init(void)
{
    huart2.Instance          = USART2;
    huart2.Init.BaudRate     = UART_BAUDRATE;
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;
    huart2.Init.StopBits     = UART_STOPBITS_1;
    huart2.Init.Parity       = UART_PARITY_NONE;
    huart2.Init.Mode         = UART_MODE_TX;
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;

    if (HAL_UART_Init(&huart2) != HAL_OK) {
        Error_Handler();
    }
}

void Fault_Trap(void)
{
    __disable_irq();
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    (void)RCC->AHB1ENR;

    /* Configure PB2 (FAULT_LED_Pin) as push-pull output and assert HIGH directly. */
    FAULT_LED_GPIO_Port->MODER =
        (FAULT_LED_GPIO_Port->MODER & ~(3UL << (2U * 2U))) | (1UL << (2U * 2U));
    FAULT_LED_GPIO_Port->OTYPER &= ~((uint32_t)FAULT_LED_Pin);
    FAULT_LED_GPIO_Port->BSRR    = (uint32_t)FAULT_LED_Pin;

    while (1) {
    }
}

void Error_Handler(void)
{
    Fault_Trap();
}

#elif defined(SIMULATION_MODE) && !defined(__arm__)

#include <stdio.h>

void Error_Handler(void)
{
    (void)fprintf(stderr, "[FATAL] Error_Handler invoked in SIMULATION_MODE.\n");
}

int main(void)
{
    fire_alarm_ctx_t ctx;
    char buf[TELEMETRY_BUF_SIZE];

    fire_alarm_init(&ctx);

    const fire_sensor_input_t sample = {500U, 930U, true};
    (void)fire_alarm_process_sample(&ctx, &sample);

    if (fire_alarm_format_telemetry(&ctx, 0U, buf, sizeof(buf)) > 0) {
        (void)printf("%s\n", buf);
    }

    return 0;
}

#else
#error "SIMULATION_MODE must not be enabled for ARM targets."
#endif /* SIMULATION_MODE */
