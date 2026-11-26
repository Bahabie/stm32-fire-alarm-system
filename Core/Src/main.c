#include "main.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef SIMULATION_MODE

ADC_HandleTypeDef  hadc1;
TIM_HandleTypeDef  htim2;
UART_HandleTypeDef huart2;

static fire_alarm_ctx_t g_fire_ctx;
static uint32_t         g_elapsed_sec = 0U;

static volatile uint8_t  g_timer_1s_flag   = 0U;
static volatile uint8_t  g_reset_btn_flag  = 0U;
static volatile uint32_t g_last_reset_tick = (uint32_t)(0U - RESET_DEBOUNCE_MS);

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_ADC1_Init(void);
static void MX_TIM2_Init(void);
static void MX_USART2_UART_Init(void);

static bool ADC_ReadChannel(uint32_t channel, uint16_t *out_value);
static void Sensors_Read(fire_sensor_input_t *input);
static void Outputs_Apply(const fire_outputs_t *outputs);
static void UART_SendLine(const char *text);

int main(void)
{
    HAL_Init();
    SystemClock_Config();

    MX_GPIO_Init();
    MX_ADC1_Init();
    MX_TIM2_Init();
    MX_USART2_UART_Init();

    fire_alarm_init(&g_fire_ctx);
    Outputs_Apply(&g_fire_ctx.outputs);

    UART_SendLine("[INFO] STM32 Fire Alarm Control System initialized.");

    __HAL_TIM_CLEAR_FLAG(&htim2, TIM_FLAG_UPDATE);
    if (HAL_TIM_Base_Start_IT(&htim2) != HAL_OK) {
        Error_Handler();
    }

    char tx_buf[TELEMETRY_BUF_SIZE];

    while (1) {
        if (g_reset_btn_flag != 0U) {
            __disable_irq();
            g_reset_btn_flag = 0U;
            __enable_irq();

            fire_sensor_input_t fresh_input;
            Sensors_Read(&fresh_input);

            fire_reset_result_t res = fire_alarm_try_reset(&g_fire_ctx, &fresh_input);
            Outputs_Apply(&g_fire_ctx.outputs);

            if (res == FIRE_RESET_REJECTED_CONDITION_ACTIVE) {
                UART_SendLine("[EVENT] Reset reddedildi: Alarm kosullari devam ediyor.");
            } else if (res == FIRE_RESET_CLEARED_TO_NORMAL) {
                UART_SendLine("[EVENT] Reset basarili: Sistem NORMAL durumuna dondu.");
            } else if (res == FIRE_RESET_CLEARED_TO_FAULT) {
                UART_SendLine("[EVENT] Reset sonrasi sensor arizasi tespit edildi: Sistem FAULT durumuna gecti.");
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
                                                  sizeof(tx_buf));
            if (len > 0) {
                UART_SendLine(tx_buf);
            }

            g_elapsed_sec++;
        }
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM2) {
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
        }
    }
}

static bool ADC_ReadChannel(uint32_t channel, uint16_t *out_value)
{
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

    (void)HAL_ADC_Stop(&hadc1);
    return ok;
}

static void Sensors_Read(fire_sensor_input_t *input)
{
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

static void UART_SendLine(const char *text)
{
    size_t len = strlen(text);
    if (len > 0U) {
        (void)HAL_UART_Transmit(&huart2,
                                (uint8_t *)text,
                                (uint16_t)len,
                                UART_TX_TIMEOUT_MS);
    }

    static const uint8_t crlf[2] = {'\r', '\n'};
    (void)HAL_UART_Transmit(&huart2, (uint8_t *)crlf, 2U, UART_TX_TIMEOUT_MS);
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

    __HAL_RCC_PWR_CLK_ENABLE();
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

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    /* Drive outputs LOW before enabling push-pull drivers to avoid startup glitches. */
    HAL_GPIO_WritePin(GPIOB,
                      ALARM_LED_Pin | BUZZER_Pin | FAULT_LED_Pin,
                      GPIO_PIN_RESET);

    GPIO_InitStruct.Pin   = ALARM_LED_Pin | BUZZER_Pin | FAULT_LED_Pin;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    GPIO_InitStruct.Pin  = RESET_BTN_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(RESET_BTN_GPIO_Port, &GPIO_InitStruct);

    HAL_NVIC_SetPriority(RESET_BTN_EXTI_IRQn, 2U, 0U);
    HAL_NVIC_EnableIRQ(RESET_BTN_EXTI_IRQn);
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
    huart2.Init.Mode         = UART_MODE_TX_RX;
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;

    if (HAL_UART_Init(&huart2) != HAL_OK) {
        Error_Handler();
    }
}

void Error_Handler(void)
{
    __disable_irq();
    HAL_GPIO_WritePin(FAULT_LED_GPIO_Port, FAULT_LED_Pin, GPIO_PIN_SET);
    while (1) {
    }
}

#else /* SIMULATION_MODE */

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

#endif /* SIMULATION_MODE */
